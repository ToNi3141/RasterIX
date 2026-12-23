// SPDX-License-Identifier: GPL-3.0-or-later
// XACP system control and RasterIX power-management register aperture; no IRQ.
`timescale 1ns/1ps
module xacp_sysctrl #(
 // 100 MHz permanent FCLK0; unsigned 32-bit avoids signed overflow at 30 s.
 parameter [31:0] AUTO_IDLE_CYCLES = 32'd3000000000
)(
 (* X_INTERFACE_INFO = "xilinx.com:signal:clock:1.0 aclk CLK", X_INTERFACE_PARAMETER = "ASSOCIATED_BUSIF S_AXI, ASSOCIATED_RESET aresetn, FREQ_HZ 100000000" *) input wire aclk,
 (* X_INTERFACE_INFO = "xilinx.com:signal:reset:1.0 aresetn RST", X_INTERFACE_PARAMETER = "POLARITY ACTIVE_LOW" *) input wire aresetn,
 (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI AWADDR", X_INTERFACE_PARAMETER = "PROTOCOL AXI4LITE, DATA_WIDTH 32, ADDR_WIDTH 16, FREQ_HZ 100000000" *) input wire [15:0] s_axi_awaddr,
 (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI AWPROT" *) input wire [2:0] s_axi_awprot, (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI AWVALID" *) input wire s_axi_awvalid, (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI AWREADY" *) output wire s_axi_awready,
 (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI WDATA" *) input wire [31:0] s_axi_wdata, (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI WSTRB" *) input wire [3:0] s_axi_wstrb, (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI WVALID" *) input wire s_axi_wvalid, (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI WREADY" *) output wire s_axi_wready,
 (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI BRESP" *) output wire [1:0] s_axi_bresp, (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI BVALID" *) output reg s_axi_bvalid, (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI BREADY" *) input wire s_axi_bready,
 (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI ARADDR" *) input wire [15:0] s_axi_araddr, (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI ARPROT" *) input wire [2:0] s_axi_arprot, (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI ARVALID" *) input wire s_axi_arvalid, (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI ARREADY" *) output wire s_axi_arready,
 (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI RDATA" *) output reg [31:0] s_axi_rdata, (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI RRESP" *) output reg [1:0] s_axi_rresp, (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI RVALID" *) output reg s_axi_rvalid, (* X_INTERFACE_INFO = "xilinx.com:interface:aximm:1.0 S_AXI RREADY" *) input wire s_axi_rready,
 input wire rix_busy, rix_triangle, rix_stall,
 input wire [11:0] pm_diag, pm_axi_raw,
 input wire [31:0] pm_heartbeat,
 input wire pm_fifo_valid, pm_live, pm_ack, pm_idle, pm_probe_ack,
 output wire pm_cmd_open, pm_axi_open, pm_park_req, pm_wake_probe
);
 reg aw_seen,w_seen;
 reg [15:0] write_addr;
 reg [31:0] write_data;
 reg [3:0] write_strb;
 reg [1:0] write_resp;
 reg armed, request_off, request_on;
 reg auto_enabled;
 reg [31:0] auto_idle_count;
 // Only the AUTO policy is pipelined. Never pipeline the safety inputs
 // to pm_ctrl, the boundary guards, or the physical CE.
 (* KEEP = "TRUE" *) reg auto_quiet_q;
 (* KEEP = "TRUE" *) reg auto_idle_expired;
 wire auto_quiet, auto_off, auto_cancel;
 wire pm_write_commit;
 wire ctrl_cmd_open, ctrl_axi_open, pm_ready, pm_sleeping;
 (* KEEP = "TRUE" *) wire pm_ce_req;
 wire [3:0] pm_state, pm_error;
 wire [31:0] pm_sleep_count, pm_wake_count;
 wire axi_quiet, axi_fault, partial_w;
 wire [15:0] reads, aw_pending, w_pending;
 // AUTO policy is independent of the physical CE wiring (GATE ECO).
 // Count only consecutive verified-idle cycles in RUN, never during sleep.
 // Do not start AUTO park on the same edge as a software write commit.
 assign pm_write_commit = aw_seen && w_seen && !s_axi_bvalid;
 assign auto_quiet = pm_live && pm_idle && (&pm_diag) && axi_quiet
                     && !axi_fault && !pm_fifo_valid;
 // The raw idle fan-in terminates at a register, not the controller timer.
 // A sampled quiet indication is advisory: SEEK/PARK/ISO still check live
 // FIFO, AXI, GPU idle and acknowledgement independently every cycle.
 always @(posedge aclk) begin
   if (!aresetn) auto_quiet_q <= 1'b0;
   else auto_quiet_q <= auto_quiet;
 end
 // Expiry is registered separately, so a 32-bit terminal comparison cannot
 // extend the path into the controller. Equality is sufficient because the
 // counter starts at zero, increments by one and saturates at expiry.
 assign auto_off = auto_enabled && armed && pm_state==4'd1 && auto_quiet_q
                   && !pm_fifo_valid && !pm_write_commit && auto_idle_expired;
 // Raw FIFO wake/cancel remains immediate. A loss of sampled quiet cancels
 // SEEK at most one clock later than before. No physical gate closes in SEEK.
 assign auto_cancel = auto_enabled && pm_state==4'd2 && (!auto_quiet_q || pm_fifo_valid);
 always @(posedge aclk) begin
   if (!aresetn || !auto_enabled || !armed || pm_state!=4'd1 ||
       !auto_quiet_q || pm_fifo_valid || pm_write_commit) begin
     auto_idle_count <= 0;
     auto_idle_expired <= 1'b0;
   end else if (!auto_idle_expired) begin
     if (auto_idle_count == AUTO_IDLE_CYCLES-32'd1)
       auto_idle_expired <= 1'b1;
     else
       auto_idle_count <= auto_idle_count + 32'd1;
   end
 end
 // Bypass the guards until explicitly armed; ordinary B2 operation at reset.
 assign pm_cmd_open = !armed || ctrl_cmd_open;
 assign pm_axi_open = !armed || ctrl_axi_open;
 // AXI accounting uses the same handshake predicates as the boundary gates.
 // Data/payload is not routed through this monitor; only the 12 control bits.
 rix_pm_axi_guard #(.AW_WIDTH(1),.AR_WIDTH(1),.W_WIDTH(1),.R_WIDTH(1),.B_WIDTH(1)) pm_monitor(
   .clk(aclk), .resetn(aresetn), .open(pm_axi_open),
   .g_awvalid(pm_axi_raw[0]), .g_aw(1'b0), .g_awready(),
   .g_wvalid(pm_axi_raw[2]), .g_wlast(pm_axi_raw[3]), .g_w(1'b0), .g_wready(),
   .g_arvalid(pm_axi_raw[5]), .g_ar(1'b0), .g_arready(),
   .g_bvalid(), .g_b(), .g_bready(pm_axi_raw[8]),
   .g_rvalid(), .g_rlast(), .g_r(), .g_rready(pm_axi_raw[11]),
   .m_awvalid(), .m_aw(), .m_awready(pm_axi_raw[1]),
   .m_wvalid(), .m_wlast(), .m_w(), .m_wready(pm_axi_raw[4]),
   .m_arvalid(), .m_ar(), .m_arready(pm_axi_raw[6]),
   .m_bvalid(pm_axi_raw[7]), .m_b(1'b0), .m_bready(),
   .m_rvalid(pm_axi_raw[9]), .m_rlast(pm_axi_raw[10]), .m_r(1'b0), .m_rready(),
   .quiet(axi_quiet), .fault(axi_fault), .reads(reads), .aw_pending(aw_pending),
   .w_pending(w_pending), .partial_w(partial_w)
 );
 rix_pm_controller #(.TIMEOUT_CYCLES(100000000)) pm_ctrl (
   .clk(aclk), .resetn(aresetn), .request_off(request_off || auto_off), .request_on(request_on || auto_cancel),
   .qualified(armed), .fifo_valid(pm_fifo_valid), .gpu_live(pm_live),
   .gpu_ack(pm_ack), .gpu_idle(pm_idle), .gpu_probe_ack(pm_probe_ack),
   .wake_probe(pm_wake_probe), .axi_quiet(axi_quiet), .axi_fault(axi_fault),
   .clock_ce(pm_ce_req), .cmd_open(ctrl_cmd_open), .axi_open(ctrl_axi_open),
   .park_req(pm_park_req), .ready(pm_ready), .sleeping(pm_sleeping),
   .state(pm_state), .error_code(pm_error),
   .sleep_count(pm_sleep_count), .wake_count(pm_wake_count)
 );
 reg [2:0] perf_sample,perf_seen;
 assign s_axi_awready=aresetn && !aw_seen && !s_axi_bvalid;
 assign s_axi_wready=aresetn && !w_seen && !s_axi_bvalid;
 assign s_axi_bresp=write_resp;
 assign s_axi_arready=aresetn && !s_axi_rvalid;
 always @(posedge aclk) begin
   if(!aresetn) begin
     aw_seen<=0;w_seen<=0;s_axi_bvalid<=0;s_axi_rvalid<=0;s_axi_rdata<=0;s_axi_rresp<=0;
     perf_sample<=0;perf_seen<=0;
     write_addr<=0;write_data<=0;write_strb<=0;write_resp<=0;
     armed<=0;request_off<=0;request_on<=0;auto_enabled<=0;
   end else begin
     perf_sample<={rix_stall,rix_triangle,rix_busy};
     perf_seen<=perf_seen|perf_sample;
     request_off<=0;request_on<=0;
     if(s_axi_awready && s_axi_awvalid) begin aw_seen<=1;write_addr<=s_axi_awaddr;end
     if(s_axi_wready && s_axi_wvalid) begin w_seen<=1;write_data<=s_axi_wdata;write_strb<=s_axi_wstrb;end
     if(s_axi_bvalid && s_axi_bready) s_axi_bvalid<=0;
     if(aw_seen && w_seen && !s_axi_bvalid) begin
       aw_seen<=0;w_seen<=0;s_axi_bvalid<=1;write_resp<=2'b10;
       if(write_strb==4'hf && write_addr==16'h100c) begin
         case(write_data)
           // Arm only at RUN, no pending errors; disarm only at RUN.
           32'h504D4152: if(pm_state==4'd1 && pm_ce_req && !axi_fault && pm_live)
                          begin armed<=1;write_resp<=0;end
           32'h504D4449: if(pm_state==4'd1 && pm_ce_req)
                          begin armed<=0;auto_enabled<=0;write_resp<=0;end
           default: ;
         endcase
       end
       if(write_strb==4'hf && write_addr==16'h1010) begin
         case(write_data)
           // Legacy ON and PARK retain their behavior and exit AUTO.
           32'd1: begin auto_enabled<=0;request_on<=1;write_resp<=0;end
           32'd2: if(armed && pm_state==4'd1 && !axi_fault)
                    begin auto_enabled<=0;request_off<=1;write_resp<=0;end
           // Explicit AUTO opt-in; from RUN or already parked SLEEP.
           // Arm atomically in RUN, so there is no separate ownership window.
           32'd3: if(!axi_fault && pm_live &&
                    ((pm_state==4'd1 && pm_ce_req) || (pm_state==4'd5 && armed)))
                    begin auto_enabled<=1;armed<=1;write_resp<=0;end
           default: ;
         endcase
       end
     end
     if(s_axi_rvalid && s_axi_rready) s_axi_rvalid<=0;
     if(s_axi_arready && s_axi_arvalid) begin
       s_axi_rvalid<=1;s_axi_rresp<=0;s_axi_rdata<=0;
       case(s_axi_araddr)
         16'h0000: s_axi_rdata<=32'h58414353; // XACS
         16'h0004: s_axi_rdata<=32'h00010000; // System-control ABI 1.0
         16'h0008: s_axi_rdata<=32'h00000007; // bit0 perf, bit1 PM diag, bit2 dry-run; physical clock gate NOT enabled
         16'h1000: s_axi_rdata<={29'b0,perf_sample};
         16'h1004: s_axi_rdata<={29'b0,perf_seen};
         16'h1008: s_axi_rdata<={20'b0,pm_diag};
         16'h1014: s_axi_rdata<={16'b0,pm_probe_ack,pm_live,pm_fifo_valid,pm_idle,pm_ack,
                               pm_axi_open,pm_cmd_open,axi_fault,axi_quiet,armed,
                               pm_ce_req,pm_sleeping,pm_state};
         16'h1018: s_axi_rdata<={28'b0,pm_error};
         16'h101c: s_axi_rdata<={16'b0,reads};
         16'h1020: s_axi_rdata<={16'b0,aw_pending};
         16'h1024: s_axi_rdata<={15'b0,partial_w,w_pending};
         16'h1028: s_axi_rdata<=pm_sleep_count;
         16'h102c: s_axi_rdata<=pm_wake_count;
         16'h1030: s_axi_rdata<=pm_heartbeat;
         // New optional register: magic AUT + bit0 policy (legacy CAPS unchanged).
         16'h1034: s_axi_rdata<=32'h41555400 | {31'b0,auto_enabled};
         default: s_axi_rresp<=2'b10;
       endcase
     end
   end
 end
endmodule
