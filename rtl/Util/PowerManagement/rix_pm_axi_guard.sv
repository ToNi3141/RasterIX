`timescale 1ns/1ps
// SPDX-License-Identifier: GPL-3.0-or-later
// AXI4 transparent boundary guard, same-source timed clocks only.
// Payload buses contain all channel sidebands; LAST explicit on W and R.
// No buffering, no fabricated responses. Isolation may only follow quiescence.
module rix_pm_axi_guard #(
    parameter integer AW_WIDTH=64, AR_WIDTH=64, W_WIDTH=72, R_WIDTH=74, B_WIDTH=10,
    parameter integer COUNT_WIDTH=16
)(
    input wire clk, resetn, open,
    input wire g_awvalid, input wire [AW_WIDTH-1:0] g_aw, output wire g_awready,
    input wire g_wvalid, g_wlast, input wire [W_WIDTH-1:0] g_w, output wire g_wready,
    input wire g_arvalid, input wire [AR_WIDTH-1:0] g_ar, output wire g_arready,
    output wire g_bvalid, output wire [B_WIDTH-1:0] g_b, input wire g_bready,
    output wire g_rvalid, g_rlast, output wire [R_WIDTH-1:0] g_r, input wire g_rready,
    output wire m_awvalid, output wire [AW_WIDTH-1:0] m_aw, input wire m_awready,
    output wire m_wvalid, m_wlast, output wire [W_WIDTH-1:0] m_w, input wire m_wready,
    output wire m_arvalid, output wire [AR_WIDTH-1:0] m_ar, input wire m_arready,
    input wire m_bvalid, input wire [B_WIDTH-1:0] m_b, output wire m_bready,
    input wire m_rvalid, m_rlast, input wire [R_WIDTH-1:0] m_r, output wire m_rready,
    output wire quiet, output reg fault=0,
    output reg [COUNT_WIDTH-1:0] reads=0, aw_pending=0, w_pending=0,
    output reg partial_w=0
);
    assign m_awvalid=open && g_awvalid; assign g_awready=open && m_awready;
    assign m_arvalid=open && g_arvalid; assign g_arready=open && m_arready;
    assign m_wvalid=open && g_wvalid; assign g_wready=open && m_wready;
    assign g_bvalid=open && m_bvalid; assign m_bready=open && g_bready;
    assign g_rvalid=open && m_rvalid; assign m_rready=open && g_rready;
    assign m_aw=open ? g_aw : 0; assign m_ar=open ? g_ar : 0;
    assign m_w=open ? g_w : 0; assign m_wlast=open && g_wlast;
    assign g_b=open ? m_b : 0; assign g_r=open ? m_r : 0; assign g_rlast=open && m_rlast;
    wire ar=m_arvalid && m_arready, rlast=m_rvalid && m_rready && m_rlast;
    wire aw=m_awvalid && m_awready, w=m_wvalid && m_wready;
    wire wlast=w && m_wlast, b=m_bvalid && m_bready;
    wire raw_valid=g_awvalid || g_wvalid || g_arvalid || m_bvalid || m_rvalid;
    assign quiet= !fault && !raw_valid && !partial_w &&
                  reads==0 && aw_pending==0 && w_pending==0;
    // Saturation on invalid accounting; fault is sticky until coordinated reset.
    // AXI4 W can precede AW. Separate AW/B and WLAST/B counts cover both orders.
    // This is a conservative global outstanding monitor, not an AXI protocol checker.
    always @(posedge clk) begin
        if (!resetn) begin reads<=0; aw_pending<=0; w_pending<=0; partial_w<=0; fault<=0; end
        else begin
            case ({ar,rlast})
                2'b10: if (&reads) fault<=1; else reads<=reads+1'b1;
                2'b01: if (reads==0) fault<=1; else reads<=reads-1'b1;
                default: ;
            endcase
            case ({aw,b})
                2'b10: if (&aw_pending) fault<=1; else aw_pending<=aw_pending+1'b1;
                2'b01: if (aw_pending==0) fault<=1; else aw_pending<=aw_pending-1'b1;
                default: ;
            endcase
            case ({wlast,b})
                2'b10: if (&w_pending) fault<=1; else w_pending<=w_pending+1'b1;
                2'b01: if (w_pending==0) fault<=1; else w_pending<=w_pending-1'b1;
                default: ;
            endcase
            if (w) partial_w <= !m_wlast;
            if (!open && raw_valid) fault <= 1;
            // A non-last read beat with no read outstanding also violates the contract.
            if (m_rvalid && m_rready && reads==0 && !ar) fault<=1;
        end
    end
endmodule

