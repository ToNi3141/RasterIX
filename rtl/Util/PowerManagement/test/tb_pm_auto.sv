// SPDX-License-Identifier: GPL-3.0-or-later
`timescale 1ns/1ps
module tb_pm_auto;
 reg clk=0; always #5 clk=~clk;
 reg resetn=0;
 reg [15:0] awaddr=0, araddr=0;
 reg awvalid=0,wvalid=0,bready=0,arvalid=0,rready=0;
 reg [31:0] wdata=0; reg [3:0] wstrb=0;
 wire awready,wready,bvalid,arready,rvalid;
 wire [1:0] bresp,rresp; wire [31:0] rdata;
 reg [11:0] diag=0, raw=0;
 reg fifo_valid=0;
 reg [31:0] heartbeat=0;
 reg gate_en=1;
 // Behavioral glitch-free gate: enable sampled at falling edge.
 // Physical CE timing is separately checked by implementation.
 always @(negedge clk) gate_en <= dut.pm_ce_req;
 wire gpu_clk=clk & gate_en;
 always @(posedge gpu_clk) if (!resetn) heartbeat<=0; else heartbeat<=heartbeat+1;
 wire live,ack,idle,probe_ack,park_req,wake_probe,cmd_open,axi_open,unused_reset;
 xacp_sysctrl #(.AUTO_IDLE_CYCLES(32'd128)) dut(
  .aclk(clk),.aresetn(resetn),
  .s_axi_awaddr(awaddr),.s_axi_awprot(3'b0),.s_axi_awvalid(awvalid),.s_axi_awready(awready),
  .s_axi_wdata(wdata),.s_axi_wstrb(wstrb),.s_axi_wvalid(wvalid),.s_axi_wready(wready),
  .s_axi_bresp(bresp),.s_axi_bvalid(bvalid),.s_axi_bready(bready),
  .s_axi_araddr(araddr),.s_axi_arprot(3'b0),.s_axi_arvalid(arvalid),.s_axi_arready(arready),
  .s_axi_rdata(rdata),.s_axi_rresp(rresp),.s_axi_rvalid(rvalid),.s_axi_rready(rready),
  .rix_busy(1'b0),.rix_triangle(1'b0),.rix_stall(1'b0),
  .pm_diag(diag),.pm_axi_raw(raw),.pm_heartbeat(heartbeat),.pm_fifo_valid(fifo_valid),
  .pm_live(live),.pm_ack(ack),.pm_idle(idle),.pm_probe_ack(probe_ack),
  .pm_cmd_open(cmd_open),.pm_axi_open(axi_open),.pm_park_req(park_req),.pm_wake_probe(wake_probe));
 // Candidate clock-off model, NOT primitive timing simulation.
 rix_pm_gpu_agent mock_agent(.gpu_clk(gpu_clk),.global_resetn(resetn),
  .park_req(park_req),.core_idle(&diag),.command_valid(cmd_open && fifo_valid),
  .wake_probe(wake_probe),.gpu_resetn(unused_reset),.live(live),.ack(ack),
  .idle(idle),.probe_ack(probe_ack));
 task automatic step(input integer n);
  repeat(n) @(negedge clk);
 endtask
 task automatic aw(input [15:0] address);
  @(negedge clk); awaddr=address;awvalid=1;
  do @(posedge clk); while(!awready);
  @(negedge clk);awvalid=0;
 endtask
 task automatic wd(input [31:0] value,input [3:0] mask);
  @(negedge clk);wdata=value;wstrb=mask;wvalid=1;
  do @(posedge clk); while(!wready);
  @(negedge clk);wvalid=0;
 endtask
 task automatic wr(input [15:0] address,input [31:0] value,input [3:0] mask,input [1:0] expected,input integer reverse_order);
  if(reverse_order) begin wd(value,mask);step(2);aw(address);end
  else begin aw(address);step(2);wd(value,mask);end
  wait(bvalid===1'b1);@(negedge clk);
  if(bresp!==expected) $fatal(1,"BRESP addr=%h got=%b want=%b",address,bresp,expected);
  // Backpressure on B: response must be held.
  step(3);if(bvalid!==1'b1 || bresp!==expected) $fatal(1,"B changed during stall");
  bready=1;step(1);bready=0;
 endtask
 task automatic rd(input [15:0] address,output [31:0] value);
  @(negedge clk); araddr=address;arvalid=1;
  do @(posedge clk); while(!arready);
  @(negedge clk);arvalid=0;
  wait(rvalid===1'b1);@(negedge clk);value=rdata;
  if(rresp!==0) $fatal(1,"RRESP addr=%h",address);
  step(2);if(rvalid!==1'b1 || rdata!==value || rresp!==0) $fatal(1,"R changed during stall");
  rready=1;step(1);rready=0;
 endtask
 task automatic require_run;
  step(20);
  if(dut.pm_state!==4'd1 || !cmd_open || !axi_open || !dut.pm_ce_req)
    $fatal(1,"expected RUN");
 endtask
 reg [31:0] value, first_heartbeat;
 initial begin
  step(8);resetn=1;require_run;
  rd(16'h0000,value);if(value!==32'h58414353) $fatal(1,"ID");
  rd(16'h0004,value);if(value!==32'h00010000) $fatal(1,"ABI");
  rd(16'h0008,value);if(value!==32'h00000007) $fatal(1,"CAPS");
  wr(16'h1010,32'd2,4'hf,2'b10,0); // refuses unarmed PARK
  wr(16'h100c,32'h504D4152,4'h7,2'b10,1); // partial write rejected
  wr(16'h100c,32'h504D4152,4'hf,2'b00,1);
  // Idle predicates not yet satisfied: PARK request cannot close gates.
  wr(16'h1010,32'd2,4'hf,2'b00,0);
  step(10);if(dut.pm_state!==4'd2 || !cmd_open || !axi_open || !dut.pm_ce_req) $fatal(1,"false idle");
  // Simulate one read burst, plus W-before-AW write transaction.
  raw=12'h060;step(1);raw=0; // ARVALID+ARREADY
  raw=12'h01c;step(1);raw=0; // WVALID+WLAST+WREADY
  raw=12'h003;step(1);raw=0; // AWVALID+AWREADY
  diag=12'hfff;step(10);
  if(dut.reads!==1 || dut.aw_pending!==1 || dut.w_pending!==1 || dut.pm_state!==4'd2)
    $fatal(1,"outstanding transaction accounting or premature park");
  rd(16'h101c,value);if(value!==1) $fatal(1,"read counter register");
  raw=12'he00;step(1);raw=0; // RREADY+RLAST+RVALID
  step(10);if(dut.pm_state!==4'd2) $fatal(1,"write still outstanding");
  raw=12'h180;step(1);raw=0; // BVALID+BREADY
  step(25);
  if(dut.pm_state!==4'd5 || dut.pm_ce_req || cmd_open || axi_open || dut.axi_fault)
    $fatal(1,"dry park did not complete");
  rd(16'h1030,first_heartbeat);step(8);rd(16'h1030,value);
  if(value!==first_heartbeat || gate_en!==1'b0) $fatal(1,"sleep clock not stopped");
  // Wake on real FIFO offer (which must be held while cmd_open is low).
  fifo_valid=1;require_run;fifo_valid=0;
  rd(16'h1030,value);if(value===first_heartbeat || gate_en!==1'b1) $fatal(1,"FIFO wake clock did not restart");
  wr(16'h1010,32'd2,4'hf,2'b00,1);step(25);
  if(dut.pm_state!==4'd5 || gate_en!==1'b0) $fatal(1,"second park failed");
  rd(16'h1030,first_heartbeat);step(8);rd(16'h1030,value);
  if(value!==first_heartbeat) $fatal(1,"second park clock not stopped");
  wr(16'h1010,32'd1,4'hf,2'b00,0);require_run;
  rd(16'h1030,value);if(value===first_heartbeat || gate_en!==1'b1) $fatal(1,"manual wake clock did not restart");
  wr(16'h100c,32'h504D4449,4'hf,2'b00,1);
  rd(16'h1028,value);if(value!==2) $fatal(1,"sleep count");
  rd(16'h102c,value);if(value!==2) $fatal(1,"wake count");
  if(dut.armed || dut.axi_fault || !cmd_open || !axi_open) $fatal(1,"final state");
  $display("PASS_LEGACY_GATE_IN_AUTO_BUILD");
  // New register; reset and legacy manual operations leave policy disabled.
  rd(16'h1034,value);if(value!==32'h41555400) $fatal(1,"AUTO disabled signature");
  step(180);if(dut.pm_state!==4'd1 || !gate_en) $fatal(1,"unarmed auto park");
  wr(16'h1010,32'd3,4'h7,2'b10,0); // partial write must not enable
  rd(16'h1034,value);if(value!==32'h41555400) $fatal(1,"partial enabled AUTO");
  // Busy GPU never parks. Enable while busy, not only in idle Workbench.
  diag=0;
  wr(16'h1010,32'd3,4'hf,2'b00,1);
  rd(16'h1034,value);if(value!==32'h41555401 || !dut.armed) $fatal(1,"AUTO enable");
  step(180);if(dut.pm_state!==4'd1 || !gate_en) $fatal(1,"busy auto park");
  // A read transaction prevents sleep even if all internal predicates are true.
  raw=12'h060;step(1);raw=0;diag=12'hfff;
  step(180);if(dut.reads!==1 || !gate_en || dut.pm_state!==4'd1) $fatal(1,"outstanding auto park");
  raw=12'he00;step(1);raw=0;
  // W before AW, then B delayed: neither write counter may be ignored.
  raw=12'h01c;step(1);raw=0;
  step(180);if(dut.w_pending!==1 || !gate_en) $fatal(1,"WLAST pending auto park");
  raw=12'h003;step(1);raw=0;
  step(180);if(dut.aw_pending!==1 || dut.w_pending!==1 || !gate_en) $fatal(1,"B pending auto park");
  raw=12'h180;step(1);raw=0;
  // A FIFO offer restarts the entire idle period.
  step(90);fifo_valid=1;step(3);fifo_valid=0;
  step(100);if(dut.pm_state!==4'd1 || !gate_en) $fatal(1,"early park after FIFO activity");
  step(70);if(dut.pm_state!==4'd5 || gate_en) $fatal(1,"AUTO did not sleep");
  rd(16'h1030,first_heartbeat);step(15);rd(16'h1030,value);
  if(value!==first_heartbeat) $fatal(1,"AUTO heartbeat running while asleep");
  // Held FIFO offer wakes; AUTO persists and re-parks after a fresh idle interval.
  fifo_valid=1;require_run;fifo_valid=0;
  rd(16'h1034,value);if(value!==32'h41555401) $fatal(1,"AUTO not persistent");
  step(80);if(dut.pm_state!==4'd1 || !gate_en) $fatal(1,"AUTO repark too soon");
  step(100);if(dut.pm_state!==4'd5 || gate_en) $fatal(1,"AUTO did not repark");
  wr(16'h1010,32'd1,4'hf,2'b00,0);require_run;
  step(180);if(dut.pm_state!==4'd1 || !gate_en) $fatal(1,"ON not persistent");
  rd(16'h1034,value);if(value!==32'h41555400) $fatal(1,"ON did not disable AUTO");
  // Race: offer just after entering SEEK must cancel automatic shutdown.
  wr(16'h1010,32'd3,4'hf,2'b00,0);
  wait(dut.pm_state===4'd2);@(negedge clk);fifo_valid=1;step(10);
  if(dut.pm_state!==4'd1 || !gate_en) $fatal(1,"SEEK cancellation failed");
  fifo_valid=0;
  // Race: new FIFO command in PARK/ISO must keep the clock active and return RUN.
  wait(dut.pm_state===4'd3);@(negedge clk);fifo_valid=1;require_run;fifo_valid=0;
  wait(dut.pm_state===4'd4);@(negedge clk);fifo_valid=1;require_run;fifo_valid=0;
  if(dut.pm_sleep_count!==4) $fatal(1,"unexpected sleep during races");
  // Manual OFF remains a safe one-shot park, with transparent FIFO wake.
  wr(16'h1010,32'd2,4'hf,2'b00,1);step(25);
  if(dut.pm_state!==4'd5 || gate_en) $fatal(1,"manual park under AUTO");
  fifo_valid=1;require_run;fifo_valid=0;
  step(180);if(dut.pm_state!==4'd1 || !gate_en) $fatal(1,"manual OFF should not repark");
  // Re-enable AUTO from an already parked manual state, then wake and repark.
  wr(16'h1010,32'd2,4'hf,2'b00,0);step(25);
  wr(16'h1010,32'd3,4'hf,2'b00,0);
  if(dut.pm_state!==4'd5 || gate_en) $fatal(1,"AUTO unexpectedly woke manual sleep");
  fifo_valid=1;require_run;fifo_valid=0;step(180);
  if(dut.pm_state!==4'd5 || gate_en) $fatal(1,"AUTO after manual sleep failed");
  // Reset while asleep: always-on controller restarts the GPU clock and disables AUTO.
  resetn=0;step(8);resetn=1;require_run;
  rd(16'h1034,value);if(value!==32'h41555400 || dut.armed) $fatal(1,"reset policy");
  step(180);if(dut.pm_state!==4'd1 || !gate_en || dut.axi_fault) $fatal(1,"reset recovery");
  // PIPE-specific races at the registered terminal count. A stale quiet
  // sample may start SEEK, but must never isolate or stop the GPU clock.
  wr(16'h1010,32'd3,4'hf,2'b00,0);
  wait(dut.auto_idle_expired===1'b1); @(negedge clk);
  if(dut.pm_state!==4'd1 || !cmd_open) $fatal(1,"expiry test not in RUN");
  diag=12'hffe; // one cycle of internal GPU activity, just at expiry
  step(1);diag=12'hfff;
  repeat(115) begin
    step(1);
    if(!gate_en || !axi_open || dut.pm_state==4'd3 || dut.pm_state==4'd4 || dut.pm_state==4'd5)
      $fatal(1,"late internal activity caused early isolation/park");
  end
  step(60);if(dut.pm_state!==4'd5 || gate_en) $fatal(1,"no repark after late activity");
  fifo_valid=1;require_run;fifo_valid=0;
  wait(dut.auto_idle_expired===1'b1);@(negedge clk);
  if(dut.pm_state!==4'd1 || !cmd_open) $fatal(1,"AXI expiry test not in RUN");
  raw=12'h060;step(1);raw=0; // one accepted read exactly at expiry
  repeat(180) begin
    step(1);
    if(dut.reads!==1 || !gate_en || !axi_open || dut.pm_state==4'd3 || dut.pm_state==4'd4 || dut.pm_state==4'd5)
      $fatal(1,"late AXI read caused early isolation/park");
  end
  raw=12'he00;step(1);raw=0;
  step(180);if(dut.pm_state!==4'd5 || gate_en) $fatal(1,"no repark after late AXI read");
  fifo_valid=1;require_run;fifo_valid=0;
  wait(dut.auto_idle_expired===1'b1);@(negedge clk);
  if(dut.pm_state!==4'd1 || !cmd_open) $fatal(1,"FIFO expiry test not in RUN");
  fifo_valid=1;step(1);fifo_valid=0;
  repeat(115) begin
    step(1);
    if(dut.pm_state!==4'd1 || !gate_en || !axi_open) $fatal(1,"FIFO at expiry did not restart timer");
  end
  step(60);if(dut.pm_state!==4'd5 || gate_en) $fatal(1,"no repark after late FIFO");
  $display("PASS_PM_AUTO_PIPE_RACES");
  $display("PASS_PM_AUTO_POLICY");$finish;
 end
 initial begin #1000000; $fatal(1,"watchdog");end
endmodule
