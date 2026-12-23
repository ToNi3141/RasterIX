`timescale 1ns/1ps
// SPDX-License-Identifier: GPL-3.0-or-later
module rix_pm_gpu_agent(
    input wire gpu_clk, global_resetn,
    input wire park_req, core_idle, command_valid, wake_probe,
    output wire gpu_resetn,
    output reg live = 0, ack = 0,
    output reg idle = 0, probe_ack = 0
);
    // Reset assertion is asynchronous; four actual GPU clock edges before release.
    // The global reset must also be sampled by the always-on controller.
    (* ASYNC_REG = "TRUE" *) reg [3:0] rst_pipe = 0;
    always @(posedge gpu_clk or negedge global_resetn)
        if (!global_resetn) rst_pipe <= 0;
        else rst_pipe <= {rst_pipe[2:0],1'b1};
    assign gpu_resetn = rst_pipe[3];
    always @(posedge gpu_clk or negedge global_resetn) begin
        if (!global_resetn) begin live <= 0; ack <= 0; idle <= 0; probe_ack <= 0; end
        else if (!gpu_resetn) begin live <= 0; ack <= 0; idle <= 0; probe_ack <= 0; end
        else begin
            live <= 1; probe_ack <= wake_probe;
            idle <= core_idle && !command_valid;
            // Not sticky: late internal activity must withdraw the acknowledgement.
            ack <= park_req && core_idle && !command_valid;
        end
    end
endmodule

