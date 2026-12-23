`timescale 1ns/1ps
// SPDX-License-Identifier: GPL-3.0-or-later
// RasterIX power-management controller for XX19g-PM-RIX+.
// Related clocks: all paths between clk and gpu_clk must be timed.
module rix_pm_controller #(
    parameter integer TIMEOUT_CYCLES = 100000000
)(
    input wire clk, resetn,
    input wire request_off, request_on,
    input wire qualified,             // tie LOW until actual GPU idle contract is proven
    input wire fifo_valid,            // raw, before the stream gate
    input wire gpu_live, gpu_ack, gpu_idle, gpu_probe_ack,
    output reg wake_probe = 0,
    input wire axi_quiet, axi_fault,
    output reg clock_ce = 1'b1,
    output wire cmd_open, axi_open, park_req,
    output wire ready, sleeping,
    output reg [3:0] state = 0,
    output reg [3:0] error_code = 0,
    output reg [31:0] sleep_count = 0, wake_count = 0
);
    localparam [3:0] BOOT=0, RUN=1, SEEK=2, PARK=3, ISO=4,
                     SLEEP=5, WAKE=6, CANCEL=7, FAULT=8, FAULT_LIVE=9;
    localparam [3:0] ERR_UNQUALIFIED=1, ERR_DRAIN=2, ERR_AXI=3,
                     ERR_PARK_LOST=4, ERR_WAKE=5, ERR_BOOT=6;
    reg [31:0] timer = 0;
    reg [1:0] quiet_cycles = 0;
    wire timed_out = (timer >= TIMEOUT_CYCLES-1);
    wire safe_idle = gpu_idle && axi_quiet && !axi_fault && gpu_live;
    // All gates remain open during drain; never stall a partially accepted packet.
    assign cmd_open = resetn && ((state==RUN) || (state==SEEK));
    assign axi_open = resetn && ((state==RUN) || (state==SEEK) ||
                                (state==PARK) || (state==CANCEL) || (state==FAULT_LIVE));
    assign park_req = resetn && ((state==PARK) || (state==ISO) || (state==SLEEP));
    assign ready = resetn && (state==RUN || state==SEEK);
    assign sleeping = resetn && (state==SLEEP);
    // resetn is synchronous to clk (global coordinated reset); CE is registered.
    always @(posedge clk) begin
        if (!resetn) begin
            state <= BOOT; clock_ce <= 1; timer <= 0; quiet_cycles <= 0;
            error_code <= 0; sleep_count <= 0; wake_count <= 0; wake_probe <= 0;
        end else begin
            if (timer != 32'hffffffff) timer <= timer+1;
            case (state)
                BOOT: begin
                    clock_ce <= 1;
                    if (gpu_live && !gpu_ack) begin state <= RUN; timer <= 0; end
                    else if (timed_out) begin state <= FAULT; error_code <= ERR_BOOT; end
                end
                RUN: begin
                    clock_ce <= 1; timer <= 0; quiet_cycles <= 0;
                    if (request_off && !request_on) begin
                        if (axi_fault) error_code <= ERR_AXI;
                        else if (!qualified) error_code <= ERR_UNQUALIFIED;
                        else begin state <= SEEK; error_code <= 0; end
                    end
                end
                SEEK: begin
                    if (axi_fault || !qualified) begin
                        state <= RUN; error_code <= axi_fault ? ERR_AXI : ERR_UNQUALIFIED;
                    end else if (request_on) state <= RUN;
                    else if (timed_out) begin state <= RUN; error_code <= ERR_DRAIN; end
                    else if (safe_idle && !fifo_valid) begin
                        if (quiet_cycles==2) begin state <= PARK; quiet_cycles <= 0; timer <= 0; end
                        else quiet_cycles <= quiet_cycles+1;
                    end else quiet_cycles <= 0;
                end
                PARK: begin
                    // Command gate closed, AXI still open until GPU confirms idle AFTER closure.
                    if (request_on || fifo_valid || !qualified || axi_fault || timed_out) begin
                        state <= CANCEL; timer <= 0;
                        if (axi_fault) error_code <= ERR_AXI;
                        else if (!qualified) error_code <= ERR_UNQUALIFIED;
                        else if (timed_out) error_code <= ERR_DRAIN;
                    end else if (gpu_ack && safe_idle) begin
                        state <= ISO; timer <= 0; quiet_cycles <= 0;
                    end
                end
                ISO: begin
                    // Keep the clock running for a guard interval after isolation.
                    // If any raw valid reappears, restore AXI without discarding it.
                    if (!safe_idle || !gpu_ack || !qualified) begin
                        state <= CANCEL; timer <= 0; error_code <= ERR_PARK_LOST;
                    end else if (request_on || fifo_valid) begin
                        state <= CANCEL; timer <= 0;
                    end else if (quiet_cycles==2) begin
                        state <= SLEEP; clock_ce <= 0; sleep_count <= sleep_count+1;
                        timer <= 0;
                    end else quiet_cycles <= quiet_cycles+1;
                end
                SLEEP: begin
                    timer <= 0;
                    if (request_on || fifo_valid || !qualified || axi_fault || !axi_quiet) begin
                        clock_ce <= 1; state <= WAKE; wake_count <= wake_count+1; wake_probe <= !wake_probe;
                        if (axi_fault || !axi_quiet) error_code <= ERR_AXI;
                    end
                end
                WAKE: begin
                    // A fresh token echo proves a GPU edge after the wake request.
                    clock_ce <= 1;
                    if (gpu_live && !gpu_ack && gpu_probe_ack==wake_probe) begin state <= RUN; timer <= 0; end
                    else if (timed_out) begin state <= FAULT; error_code <= ERR_WAKE; end
                end
                CANCEL: begin
                    // AXI reopened, ingress waits for the GPU to see park_req=0.
                    clock_ce <= 1;
                    if (gpu_live && !gpu_ack) begin state <= RUN; timer <= 0; end
                    else if (timed_out) begin state <= FAULT_LIVE; error_code <= ERR_WAKE; end
                end
                FAULT, FAULT_LIVE: begin
                    // In a wake/boot failure keep clock on, quarantine command ingress.
                    // FAULT holds both gates shut; FAULT_LIVE keeps AXI open (clock never stopped).
                    // Recovery requires coordinated global reset.
                    clock_ce <= 1;
                end
                default: begin state <= FAULT; clock_ce <= 1; error_code <= ERR_BOOT; end
            endcase
        end
    end
endmodule

