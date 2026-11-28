// RasterIX
// https://github.com/ToNi3141/RasterIX
// Copyright (c) 2026 ToNi3141

// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.

// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

// AXI4 slave to Avalon MM master bridge.
//
// - Fixed 16-bit data width (1:1 mapping, no width conversion).
// - Only INCR bursts are supported on the AXI side; they map directly to
//   Avalon burst transfers.
// - AXI byte addresses are right-shifted by 1 to produce Avalon word
//   addresses (16-bit / 2-byte words).
// - Zero bubble: the AXI channels are wired combinationally to the Avalon
//   port. A new command is on the bus in the cycle in which the previous
//   one was accepted (avm_waitrequest low).
// - Address and burstcount are only valid on the first beat of an Avalon
//   burst, so the AR and AW channels share one address/burstcount mux.
//   The burstcount is held during a write burst.
// - Read and write channels share the Avalon port via round-robin
//   arbitration.  When both channels have pending requests the one that
//   was NOT last served wins.
// - A command which is stalled by avm_waitrequest is locked and not
//   withdrawn by the arbiter.
// - Reads: Two read bursts can be in flight (pending and active slot).
//   A read is only issued when its complete burst fits into the read FIFO.
//   Bursts larger than the FIFO are never issued.
// - Writes: A write starts when awvalid and wvalid are set and the B
//   channel is free (or freed in this cycle).  bready must not be
//   withdrawn while bvalid is set.

module AxiToAvalonBridge #(
    parameter ADDR_WIDTH = 32,
    parameter ID_WIDTH   = 8
) (
    input  wire                         aclk,
    input  wire                         resetn,

    // -------------------------------------------------------------------
    // AXI4 Slave – Write Address Channel
    // -------------------------------------------------------------------
    input  wire [ID_WIDTH - 1 : 0]      s_axi_awid,
    input  wire [ADDR_WIDTH - 1 : 0]    s_axi_awaddr,
    input  wire [ 7 : 0]                s_axi_awlen,
    input  wire [ 2 : 0]                s_axi_awsize,
    input  wire [ 1 : 0]                s_axi_awburst,
    input  wire                         s_axi_awvalid,
    output wire                         s_axi_awready,

    // AXI4 Slave – Write Data Channel
    input  wire [15 : 0]                s_axi_wdata,
    input  wire [ 1 : 0]                s_axi_wstrb,
    input  wire                         s_axi_wlast,
    input  wire                         s_axi_wvalid,
    output wire                         s_axi_wready,

    // AXI4 Slave – Write Response Channel
    output reg [ID_WIDTH - 1 : 0]       s_axi_bid,
    output wire [ 1 : 0]                s_axi_bresp,
    output reg                          s_axi_bvalid,
    input  wire                         s_axi_bready,

    // -------------------------------------------------------------------
    // AXI4 Slave – Read Address Channel
    // -------------------------------------------------------------------
    input  wire [ID_WIDTH - 1 : 0]      s_axi_arid,
    input  wire [ADDR_WIDTH - 1 : 0]    s_axi_araddr,
    input  wire [ 7 : 0]                s_axi_arlen,
    input  wire [ 2 : 0]                s_axi_arsize,
    input  wire [ 1 : 0]                s_axi_arburst,
    input  wire                         s_axi_arvalid,
    output wire                         s_axi_arready,

    // AXI4 Slave – Read Data Channel
    output wire [ID_WIDTH - 1 : 0]      s_axi_rid,
    output wire [15 : 0]                s_axi_rdata,
    output wire [ 1 : 0]                s_axi_rresp,
    output wire                         s_axi_rlast,
    output wire                         s_axi_rvalid,
    input  wire                         s_axi_rready,

    // -------------------------------------------------------------------
    // Avalon MM Master
    // -------------------------------------------------------------------
    output wire                         avm_write,
    output wire                         avm_read,
    output wire [ADDR_WIDTH - 1 : 0]    avm_address,
    output wire [15 : 0]                avm_writedata,
    output wire [ 1 : 0]                avm_byteenable,
    output wire [ 7 : 0]                avm_burstcount,
    input  wire [15 : 0]                avm_readdata,
    input  wire                         avm_readdatavalid,
    input  wire                         avm_waitrequest
);
    localparam R_FIFO_LGFLEN = 7;
    localparam R_FIFO_DEPTH  = 1 << R_FIFO_LGFLEN;

    // -- Arbiter --
    reg                         was_last_read;      // Last served channel was the read channel
    reg                         cmd_lock_sel;       // A command is stalled by waitrequest
    reg                         cmd_lock_sel_read;  // The stalled command is a read
    wire                        r_req;
    wire                        w_req;
    wire                        sel_read;
    wire                        sel_write;

    // -- Write channel --
    reg                         w_act_burst;    // Write burst is running (first beat accepted, wlast not yet)
    reg  [ 7 : 0]               w_len;          // Burstcount of the running write burst
    wire                        w_beat;
    wire                        aw_hs;

    // -- Read channel --
    reg                         r_pend_valid;   // Burst requested, no data yet
    reg  [ID_WIDTH - 1 : 0]     r_pend_id;
    reg  [ 7 : 0]               r_pend_len;     // Beats - 1
    reg                         r_act_valid;    // Burst which is currently delivering data
    reg  [ID_WIDTH - 1 : 0]     r_act_id;
    reg  [ 7 : 0]               r_act_cnt;      // Remaining beats - 1
    reg  [R_FIFO_LGFLEN : 0]    r_reserved;     // FIFO entries used or reserved by issued reads
    wire [ 9 : 0]               r_reserve_new;
    wire [ID_WIDTH - 1 : 0]     r_cur_id;
    wire [ 7 : 0]               r_cur_cnt;
    wire                        r_last;         // last beat of the burst (rlast)
    wire                        ar_hs;
    wire                        r_pop;

    wire                        r_fifo_full;
    wire                        r_fifo_empty;

    // -------------------------------------------------------------------
    // Arbiter
    // -------------------------------------------------------------------
    assign r_reserve_new = { 2'b00, r_reserved } + { 2'b00, s_axi_arlen } + 10'd1;

    assign r_req = s_axi_arvalid && !r_pend_valid && (r_reserve_new <= R_FIFO_DEPTH);
    assign w_req = s_axi_awvalid && s_axi_wvalid && (!s_axi_bvalid || s_axi_bready);

    assign sel_read  = !w_act_burst && (cmd_lock_sel ? cmd_lock_sel_read  : (r_req && !(w_req && was_last_read)));
    assign sel_write = !w_act_burst && (cmd_lock_sel ? !cmd_lock_sel_read : (w_req && !(r_req && !was_last_read)));

    // -------------------------------------------------------------------
    // Avalon
    // -------------------------------------------------------------------
    assign avm_read       = sel_read;
    assign avm_write      = (w_act_burst || sel_write) && s_axi_wvalid;
    assign avm_address    = (sel_read ? s_axi_araddr : s_axi_awaddr) >> 1;  // Convert byte address to word address
    assign avm_burstcount = w_act_burst ? w_len : (sel_read ? s_axi_arlen : s_axi_awlen) + 8'd1;  // AXI burst length is number of beats - 1
    assign avm_writedata  = s_axi_wdata;
    assign avm_byteenable = s_axi_wstrb;

    // -------------------------------------------------------------------
    // AXI handshakes
    // -------------------------------------------------------------------
    assign s_axi_arready = sel_read && !avm_waitrequest;
    assign s_axi_awready = sel_write && !avm_waitrequest;
    assign s_axi_wready  = (w_act_burst || sel_write) && !avm_waitrequest;
    assign s_axi_bresp   = 2'b00; // OKAY
    assign s_axi_rresp   = 2'b00; // OKAY

    assign ar_hs  = s_axi_arvalid && s_axi_arready;
    assign aw_hs  = s_axi_awvalid && s_axi_awready;
    assign w_beat = s_axi_wvalid && s_axi_wready;
    assign r_pop  = s_axi_rvalid && s_axi_rready;

    // -------------------------------------------------------------------
    // Read data
    // -------------------------------------------------------------------
    assign r_cur_id  = r_act_valid ? r_act_id : r_pend_id;
    assign r_cur_cnt = r_act_valid ? r_act_cnt : r_pend_len;
    assign r_last    = (r_cur_cnt == 0);

    sfifo #(
        .BW             (ID_WIDTH + 1 + 16),  // { rid, rlast, rdata }
        .LGFLEN         (R_FIFO_LGFLEN),
        .OPT_ASYNC_READ (1'b0)
    ) r_fifo_inst (
        .i_clk          (aclk),
        .i_reset        (!resetn),

        .i_wr           (avm_readdatavalid),
        .i_data         ({ r_cur_id, r_last, avm_readdata }),

        .o_full         (r_fifo_full),
        .o_fill         (),

        .i_rd           (s_axi_rready),
        .o_data         ({ s_axi_rid, s_axi_rlast, s_axi_rdata }),
        .o_empty        (r_fifo_empty)
    );
    assign s_axi_rvalid = !r_fifo_empty;

    always @(posedge aclk)
    begin
        if (!resetn) begin
            was_last_read     <= 1'b0;
            cmd_lock_sel      <= 1'b0;
            cmd_lock_sel_read <= 1'b0;
            w_act_burst       <= 1'b0;
            s_axi_bvalid      <= 1'b0;
            r_pend_valid      <= 1'b0;
            r_act_valid       <= 1'b0;
            r_reserved        <= 0;
        end
        else
        begin
            // Arbiter
            cmd_lock_sel      <= (sel_read || sel_write) && avm_waitrequest;
            cmd_lock_sel_read <= sel_read;
            if (ar_hs)
            begin
                was_last_read <= 1'b1;
            end
            if (aw_hs)
            begin
                was_last_read <= 1'b0;
            end

            // Write channel
            if (aw_hs)
            begin
                s_axi_bid <= s_axi_awid;
                w_len     <= s_axi_awlen + 8'd1;
            end
            if (s_axi_bready)
            begin
                s_axi_bvalid <= 1'b0;
            end
            if (w_beat)
            begin
                w_act_burst <= !s_axi_wlast;
                if (s_axi_wlast)
                begin
                    s_axi_bvalid <= 1'b1;
                end
            end

            // Read channel
            if (ar_hs)
            begin
                r_pend_valid <= 1'b1;
                r_pend_id    <= s_axi_arid;
                r_pend_len   <= s_axi_arlen;
            end
            if (avm_readdatavalid)
            begin
                r_act_valid <= !r_last;
                r_act_id    <= r_cur_id;
                r_act_cnt   <= r_cur_cnt - 8'd1;
                if (!r_act_valid)
                begin
                    r_pend_valid <= 1'b0;
                end
            end

            case ({ ar_hs, r_pop })
            2'b10:   r_reserved <= r_reserve_new[R_FIFO_LGFLEN : 0];
            2'b01:   r_reserved <= r_reserved - 1'b1;
            2'b11:   r_reserved <= r_reserve_new[R_FIFO_LGFLEN : 0] - 1'b1;
            default: begin end
            endcase
        end
    end
endmodule
