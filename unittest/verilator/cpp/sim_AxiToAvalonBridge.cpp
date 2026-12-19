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

#include "general.hpp"

#include "VAxiToAvalonBridge.h"

// The bridge connects AXI and Avalon combinationally. Therefore every cycle is:
//   inputs
//   eval()  -> the combinational outputs of this cycle are visible
//   outputs
//   rr::ut::clk(t)

namespace
{

void initInputs(VAxiToAvalonBridge* t)
{
    t->s_axi_awid = 0;
    t->s_axi_awaddr = 0;
    t->s_axi_awlen = 0;
    t->s_axi_awsize = 1; // 16-bit
    t->s_axi_awburst = 1; // INCR
    t->s_axi_awvalid = 0;

    t->s_axi_wdata = 0;
    t->s_axi_wstrb = 0x3;
    t->s_axi_wlast = 0;
    t->s_axi_wvalid = 0;

    t->s_axi_bready = 1;

    t->s_axi_arid = 0;
    t->s_axi_araddr = 0;
    t->s_axi_arlen = 0;
    t->s_axi_arsize = 1; // 16-bit
    t->s_axi_arburst = 1; // INCR
    t->s_axi_arvalid = 0;

    t->s_axi_rready = 1;

    t->avm_readdata = 0;
    t->avm_readdatavalid = 0;
    t->avm_waitrequest = 0;
}

} // namespace

// ===================================================================
// Back to back transfers.
// The Avalon slave never stalls (waitrequest is always low) and returns read data one cycle after the command.
// This is the maximum performance: The commands have to follow each other without a single idle cycle.
// ===================================================================

// The read data stream has no gap. The command bus has one idle cycle in cycle 1, because the pending
// slot is only released with the first data beat of the first read.
TEST_CASE("r -> r back to back", "[VAxiToAvalonBridge]")
{
    VAxiToAvalonBridge* t = rr::ut::makeTop<VAxiToAvalonBridge>();
    initInputs(t);
    rr::ut::reset(t);

    // -- Cycle 0: First read is on the bus in the cycle in which it is requested --
    t->s_axi_arvalid = 1;
    t->s_axi_arid = 1;
    t->s_axi_araddr = 0x100;
    t->s_axi_arlen = 1;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_address == (0x100 >> 1));
    CHECK(t->avm_burstcount == 2);
    CHECK(t->s_axi_arready == 1);
    rr::ut::clk(t);

    // -- Cycle 1: First data beat. The second read waits for the pending slot --
    t->s_axi_arid = 2;
    t->s_axi_araddr = 0x200;
    t->avm_readdatavalid = 1;
    t->avm_readdata = 0xa0;
    t->eval();
    CHECK(t->avm_read == 0);
    CHECK(t->s_axi_arready == 0);
    rr::ut::clk(t);

    // -- Cycle 2: The second read is on the bus directly after the pending slot is released --
    t->avm_readdata = 0xa1;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_address == (0x200 >> 1));
    CHECK(t->avm_burstcount == 2);
    CHECK(t->s_axi_arready == 1);
    CHECK(t->s_axi_rvalid == 1);
    CHECK(t->s_axi_rid == 1);
    CHECK(t->s_axi_rdata == 0xa0);
    CHECK(t->s_axi_rlast == 0);
    rr::ut::clk(t);

    // -- Cycle 3 --
    t->s_axi_arvalid = 0;
    t->avm_readdata = 0xb0;
    t->eval();
    CHECK(t->avm_read == 0);
    CHECK(t->s_axi_rvalid == 1);
    CHECK(t->s_axi_rid == 1);
    CHECK(t->s_axi_rdata == 0xa1);
    CHECK(t->s_axi_rlast == 1);
    rr::ut::clk(t);

    // -- Cycle 4 --
    t->avm_readdata = 0xb1;
    t->eval();
    CHECK(t->s_axi_rvalid == 1);
    CHECK(t->s_axi_rid == 2);
    CHECK(t->s_axi_rdata == 0xb0);
    CHECK(t->s_axi_rlast == 0);
    rr::ut::clk(t);

    // -- Cycle 5 --
    t->avm_readdatavalid = 0;
    t->eval();
    CHECK(t->s_axi_rvalid == 1);
    CHECK(t->s_axi_rid == 2);
    CHECK(t->s_axi_rdata == 0xb1);
    CHECK(t->s_axi_rlast == 1);
    rr::ut::clk(t);

    // -- Cycle 6 --
    t->eval();
    CHECK(t->s_axi_rvalid == 0);
    rr::ut::clk(t);

    delete t;
}

TEST_CASE("w -> w back to back", "[VAxiToAvalonBridge]")
{
    VAxiToAvalonBridge* t = rr::ut::makeTop<VAxiToAvalonBridge>();
    initInputs(t);
    rr::ut::reset(t);

    // -- Cycle 0: First beat of the first write is on the bus in the cycle in which it is requested --
    t->s_axi_awvalid = 1;
    t->s_axi_awid = 1;
    t->s_axi_awaddr = 0x100;
    t->s_axi_awlen = 1;
    t->s_axi_wvalid = 1;
    t->s_axi_wdata = 0xa0;
    t->eval();
    CHECK(t->avm_write == 1);
    CHECK(t->avm_address == (0x100 >> 1));
    CHECK(t->avm_burstcount == 2);
    CHECK(t->avm_writedata == 0xa0);
    CHECK(t->avm_byteenable == 0x3);
    CHECK(t->s_axi_awready == 1);
    CHECK(t->s_axi_wready == 1);
    rr::ut::clk(t);

    // -- Cycle 1: Second beat. The second write is presented and has to wait for the burst --
    t->s_axi_awid = 2;
    t->s_axi_awaddr = 0x200;
    t->s_axi_wdata = 0xa1;
    t->s_axi_wlast = 1;
    t->eval();
    CHECK(t->avm_write == 1);
    CHECK(t->avm_burstcount == 2);
    CHECK(t->avm_writedata == 0xa1);
    CHECK(t->s_axi_awready == 0);
    CHECK(t->s_axi_wready == 1);
    rr::ut::clk(t);

    // -- Cycle 2: The second write follows directly, even though the B response of the first is pending --
    t->s_axi_wdata = 0xb0;
    t->s_axi_wlast = 0;
    t->eval();
    CHECK(t->s_axi_bvalid == 1);
    CHECK(t->s_axi_bid == 1);
    CHECK(t->avm_write == 1);
    CHECK(t->avm_address == (0x200 >> 1));
    CHECK(t->avm_burstcount == 2);
    CHECK(t->avm_writedata == 0xb0);
    CHECK(t->s_axi_awready == 1);
    CHECK(t->s_axi_wready == 1);
    rr::ut::clk(t);

    // -- Cycle 3 --
    t->s_axi_awvalid = 0;
    t->s_axi_wdata = 0xb1;
    t->s_axi_wlast = 1;
    t->eval();
    CHECK(t->s_axi_bvalid == 0);
    CHECK(t->avm_write == 1);
    CHECK(t->avm_burstcount == 2);
    CHECK(t->avm_writedata == 0xb1);
    CHECK(t->s_axi_wready == 1);
    rr::ut::clk(t);

    // -- Cycle 4 --
    t->s_axi_wvalid = 0;
    t->s_axi_wlast = 0;
    t->eval();
    CHECK(t->avm_write == 0);
    CHECK(t->s_axi_bvalid == 1);
    CHECK(t->s_axi_bid == 2);
    CHECK(t->s_axi_bresp == 0);
    rr::ut::clk(t);

    delete t;
}

TEST_CASE("r -> w back to back", "[VAxiToAvalonBridge]")
{
    VAxiToAvalonBridge* t = rr::ut::makeTop<VAxiToAvalonBridge>();
    initInputs(t);
    rr::ut::reset(t);

    // -- Cycle 0: Read --
    t->s_axi_arvalid = 1;
    t->s_axi_arid = 1;
    t->s_axi_araddr = 0x100;
    t->s_axi_arlen = 1;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_burstcount == 2);
    CHECK(t->s_axi_arready == 1);
    rr::ut::clk(t);

    // -- Cycle 1: The write follows directly --
    t->s_axi_arvalid = 0;
    t->s_axi_awvalid = 1;
    t->s_axi_awid = 2;
    t->s_axi_awaddr = 0x200;
    t->s_axi_awlen = 1;
    t->s_axi_wvalid = 1;
    t->s_axi_wdata = 0xc0;
    t->avm_readdatavalid = 1;
    t->avm_readdata = 0xbe00;
    t->eval();
    CHECK(t->avm_read == 0);
    CHECK(t->avm_write == 1);
    CHECK(t->avm_address == (0x200 >> 1));
    CHECK(t->avm_burstcount == 2);
    CHECK(t->avm_writedata == 0xc0);
    CHECK(t->s_axi_awready == 1);
    CHECK(t->s_axi_wready == 1);
    rr::ut::clk(t);

    // -- Cycle 2 --
    t->s_axi_wdata = 0xc1;
    t->s_axi_wlast = 1;
    t->avm_readdata = 0xbe01;
    t->eval();
    CHECK(t->avm_write == 1);
    CHECK(t->avm_burstcount == 2);
    CHECK(t->avm_writedata == 0xc1);
    CHECK(t->s_axi_wready == 1);
    CHECK(t->s_axi_rvalid == 1);
    CHECK(t->s_axi_rid == 1);
    CHECK(t->s_axi_rdata == 0xbe00);
    CHECK(t->s_axi_rlast == 0);
    rr::ut::clk(t);

    // -- Cycle 3 --
    t->s_axi_awvalid = 0;
    t->s_axi_wvalid = 0;
    t->s_axi_wlast = 0;
    t->avm_readdatavalid = 0;
    t->eval();
    CHECK(t->avm_write == 0);
    CHECK(t->s_axi_bvalid == 1);
    CHECK(t->s_axi_bid == 2);
    CHECK(t->s_axi_rvalid == 1);
    CHECK(t->s_axi_rid == 1);
    CHECK(t->s_axi_rdata == 0xbe01);
    CHECK(t->s_axi_rlast == 1);
    rr::ut::clk(t);

    delete t;
}

TEST_CASE("w -> r back to back", "[VAxiToAvalonBridge]")
{
    VAxiToAvalonBridge* t = rr::ut::makeTop<VAxiToAvalonBridge>();
    initInputs(t);
    rr::ut::reset(t);

    // -- Cycle 0: Write --
    t->s_axi_awvalid = 1;
    t->s_axi_awid = 1;
    t->s_axi_awaddr = 0x200;
    t->s_axi_awlen = 1;
    t->s_axi_wvalid = 1;
    t->s_axi_wdata = 0xa0;
    t->eval();
    CHECK(t->avm_write == 1);
    CHECK(t->avm_burstcount == 2);
    CHECK(t->s_axi_awready == 1);
    CHECK(t->s_axi_wready == 1);
    rr::ut::clk(t);

    // -- Cycle 1: Last beat of the write. The read is presented and waits for the burst --
    t->s_axi_awvalid = 0;
    t->s_axi_wdata = 0xa1;
    t->s_axi_wlast = 1;
    t->s_axi_arvalid = 1;
    t->s_axi_arid = 2;
    t->s_axi_araddr = 0x100;
    t->s_axi_arlen = 1;
    t->eval();
    CHECK(t->avm_write == 1);
    CHECK(t->avm_read == 0);
    CHECK(t->avm_writedata == 0xa1);
    CHECK(t->s_axi_arready == 0);
    rr::ut::clk(t);

    // -- Cycle 2: The read follows directly --
    t->s_axi_wvalid = 0;
    t->s_axi_wlast = 0;
    t->eval();
    CHECK(t->avm_write == 0);
    CHECK(t->avm_read == 1);
    CHECK(t->avm_address == (0x100 >> 1));
    CHECK(t->avm_burstcount == 2);
    CHECK(t->s_axi_arready == 1);
    CHECK(t->s_axi_bvalid == 1);
    CHECK(t->s_axi_bid == 1);
    rr::ut::clk(t);

    // -- Cycle 3: Read data --
    t->s_axi_arvalid = 0;
    t->avm_readdatavalid = 1;
    t->avm_readdata = 0x5600;
    t->eval();
    CHECK(t->s_axi_bvalid == 0);
    rr::ut::clk(t);

    // -- Cycle 4 --
    t->avm_readdata = 0x5601;
    t->eval();
    CHECK(t->s_axi_rvalid == 1);
    CHECK(t->s_axi_rid == 2);
    CHECK(t->s_axi_rdata == 0x5600);
    CHECK(t->s_axi_rlast == 0);
    rr::ut::clk(t);

    // -- Cycle 5 --
    t->avm_readdatavalid = 0;
    t->eval();
    CHECK(t->s_axi_rvalid == 1);
    CHECK(t->s_axi_rdata == 0x5601);
    CHECK(t->s_axi_rlast == 1);
    rr::ut::clk(t);

    delete t;
}

// A read which does not fit into the FIFO must not delay a pending write.
TEST_CASE("r -> w back to back when the read FIFO is full", "[VAxiToAvalonBridge]")
{
    VAxiToAvalonBridge* t = rr::ut::makeTop<VAxiToAvalonBridge>();
    initInputs(t);
    rr::ut::reset(t);

    // -- Cycle 0: Read of 128 beats, this reserves the whole FIFO. Nobody reads the FIFO --
    t->s_axi_rready = 0;
    t->s_axi_arvalid = 1;
    t->s_axi_arid = 1;
    t->s_axi_araddr = 0x100;
    t->s_axi_arlen = 127;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_burstcount == 128);
    rr::ut::clk(t);

    // -- Cycle 1: A second read and a write are presented. The write is served and the read waits for the pending slot --
    t->s_axi_arid = 2;
    t->s_axi_araddr = 0x800;
    t->s_axi_arlen = 0;
    t->s_axi_awvalid = 1;
    t->s_axi_awid = 3;
    t->s_axi_awaddr = 0x300;
    t->s_axi_wvalid = 1;
    t->s_axi_wdata = 0x1111;
    t->s_axi_wlast = 1;
    t->eval();
    CHECK(t->avm_read == 0);
    CHECK(t->avm_write == 1);
    CHECK(t->avm_address == (0x300 >> 1));
    CHECK(t->s_axi_awready == 1);
    CHECK(t->s_axi_wready == 1);
    rr::ut::clk(t);

    // -- Cycle 2: First data beat. The pending slot is still occupied --
    t->s_axi_awid = 4;
    t->s_axi_awaddr = 0x400;
    t->s_axi_wdata = 0x2222;
    t->avm_readdatavalid = 1;
    t->avm_readdata = 0;
    t->eval();
    CHECK(t->avm_read == 0);
    CHECK(t->avm_write == 1);
    CHECK(t->avm_address == (0x400 >> 1));
    rr::ut::clk(t);

    // -- Cycle 3: The write was served last, so the read would be next. But it does not fit into the FIFO --
    t->s_axi_awid = 5;
    t->s_axi_awaddr = 0x500;
    t->s_axi_wdata = 0x3333;
    t->avm_readdata = 1;
    t->eval();
    CHECK(t->avm_read == 0);
    CHECK(t->avm_write == 1);
    CHECK(t->avm_address == (0x500 >> 1));
    CHECK(t->avm_writedata == 0x3333);
    CHECK(t->s_axi_awready == 1);
    CHECK(t->s_axi_wready == 1);
    CHECK(t->s_axi_rvalid == 1);
    CHECK(t->s_axi_rid == 1);
    CHECK(t->s_axi_rdata == 0);
    CHECK(t->s_axi_rlast == 0);
    rr::ut::clk(t);

    // -- Cycle 4: First entry is removed from the FIFO --
    t->s_axi_awvalid = 0;
    t->s_axi_wvalid = 0;
    t->s_axi_wlast = 0;
    t->s_axi_rready = 1;
    t->avm_readdata = 2;
    t->eval();
    CHECK(t->avm_read == 0);
    CHECK(t->s_axi_rdata == 0);
    rr::ut::clk(t);

    // -- Cycle 5: There is space, the read is on the bus --
    t->avm_readdata = 3;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_address == (0x800 >> 1));
    CHECK(t->avm_burstcount == 1);
    CHECK(t->s_axi_arready == 1);
    CHECK(t->s_axi_rdata == 1);
    rr::ut::clk(t);

    delete t;
}

// ===================================================================
// Stalls. The Avalon slave blocks commands and beats with waitrequest.
// ===================================================================

TEST_CASE("stalled read command is held and accepted when the slave is free", "[VAxiToAvalonBridge]")
{
    VAxiToAvalonBridge* t = rr::ut::makeTop<VAxiToAvalonBridge>();
    initInputs(t);
    rr::ut::reset(t);

    // -- Cycle 0: Slave is busy --
    t->avm_waitrequest = 1;
    t->s_axi_arvalid = 1;
    t->s_axi_arid = 1;
    t->s_axi_araddr = 0x100;
    t->s_axi_arlen = 1;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_address == (0x100 >> 1));
    CHECK(t->avm_burstcount == 2);
    CHECK(t->s_axi_arready == 0);
    rr::ut::clk(t);

    // -- Cycle 1: A write is presented, but the stalled read is not withdrawn --
    t->s_axi_awvalid = 1;
    t->s_axi_awid = 2;
    t->s_axi_awaddr = 0x200;
    t->s_axi_wvalid = 1;
    t->s_axi_wdata = 0x1234;
    t->s_axi_wlast = 1;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_write == 0);
    CHECK(t->avm_address == (0x100 >> 1));
    CHECK(t->avm_burstcount == 2);
    CHECK(t->s_axi_arready == 0);
    CHECK(t->s_axi_awready == 0);
    rr::ut::clk(t);

    // -- Cycle 2: Slave is free, the read is accepted --
    t->avm_waitrequest = 0;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_write == 0);
    CHECK(t->s_axi_arready == 1);
    CHECK(t->s_axi_awready == 0);
    rr::ut::clk(t);

    // -- Cycle 3: Slave is busy again. The write waits, the first beat arrives --
    t->s_axi_arvalid = 0;
    t->avm_waitrequest = 1;
    t->avm_readdatavalid = 1;
    t->avm_readdata = 0xa0;
    t->eval();
    CHECK(t->avm_read == 0);
    CHECK(t->avm_write == 1);
    CHECK(t->avm_address == (0x200 >> 1));
    CHECK(t->s_axi_awready == 0);
    CHECK(t->s_axi_wready == 0);
    rr::ut::clk(t);

    // -- Cycle 4 --
    t->avm_readdata = 0xa1;
    t->eval();
    CHECK(t->avm_write == 1);
    CHECK(t->avm_writedata == 0x1234);
    CHECK(t->s_axi_wready == 0);
    CHECK(t->s_axi_rvalid == 1);
    CHECK(t->s_axi_rid == 1);
    CHECK(t->s_axi_rdata == 0xa0);
    CHECK(t->s_axi_rlast == 0);
    rr::ut::clk(t);

    // -- Cycle 5: Slave is free, the write is accepted --
    t->avm_readdatavalid = 0;
    t->avm_waitrequest = 0;
    t->eval();
    CHECK(t->avm_write == 1);
    CHECK(t->s_axi_awready == 1);
    CHECK(t->s_axi_wready == 1);
    CHECK(t->s_axi_rvalid == 1);
    CHECK(t->s_axi_rdata == 0xa1);
    CHECK(t->s_axi_rlast == 1);
    rr::ut::clk(t);

    // -- Cycle 6 --
    t->s_axi_awvalid = 0;
    t->s_axi_wvalid = 0;
    t->s_axi_wlast = 0;
    t->eval();
    CHECK(t->avm_write == 0);
    CHECK(t->s_axi_bvalid == 1);
    CHECK(t->s_axi_bid == 2);
    rr::ut::clk(t);

    delete t;
}

TEST_CASE("stalled write command and beat are held and accepted when the slave is free", "[VAxiToAvalonBridge]")
{
    VAxiToAvalonBridge* t = rr::ut::makeTop<VAxiToAvalonBridge>();
    initInputs(t);
    rr::ut::reset(t);

    // -- Cycle 0: Slave is busy --
    t->avm_waitrequest = 1;
    t->s_axi_awvalid = 1;
    t->s_axi_awid = 1;
    t->s_axi_awaddr = 0x100;
    t->s_axi_awlen = 1;
    t->s_axi_wvalid = 1;
    t->s_axi_wdata = 0xa0;
    t->eval();
    CHECK(t->avm_write == 1);
    CHECK(t->avm_address == (0x100 >> 1));
    CHECK(t->avm_burstcount == 2);
    CHECK(t->avm_writedata == 0xa0);
    CHECK(t->s_axi_awready == 0);
    CHECK(t->s_axi_wready == 0);
    rr::ut::clk(t);

    // -- Cycle 1: A read is presented, but the stalled write is not withdrawn --
    t->s_axi_arvalid = 1;
    t->s_axi_arid = 2;
    t->s_axi_araddr = 0x300;
    t->eval();
    CHECK(t->avm_write == 1);
    CHECK(t->avm_read == 0);
    CHECK(t->avm_address == (0x100 >> 1));
    CHECK(t->avm_burstcount == 2);
    CHECK(t->s_axi_arready == 0);
    rr::ut::clk(t);

    // -- Cycle 2: Slave is free, first beat is accepted --
    t->avm_waitrequest = 0;
    t->eval();
    CHECK(t->avm_write == 1);
    CHECK(t->avm_writedata == 0xa0);
    CHECK(t->s_axi_awready == 1);
    CHECK(t->s_axi_wready == 1);
    CHECK(t->s_axi_arready == 0);
    rr::ut::clk(t);

    // -- Cycle 3: Slave blocks the second beat. Data and burstcount are held --
    t->s_axi_awvalid = 0;
    t->s_axi_wdata = 0xa1;
    t->s_axi_wlast = 1;
    t->avm_waitrequest = 1;
    t->eval();
    CHECK(t->avm_write == 1);
    CHECK(t->avm_read == 0);
    CHECK(t->avm_burstcount == 2);
    CHECK(t->avm_writedata == 0xa1);
    CHECK(t->s_axi_wready == 0);
    rr::ut::clk(t);

    // -- Cycle 4: Second beat is accepted --
    t->avm_waitrequest = 0;
    t->eval();
    CHECK(t->avm_write == 1);
    CHECK(t->avm_read == 0);
    CHECK(t->avm_burstcount == 2);
    CHECK(t->avm_writedata == 0xa1);
    CHECK(t->s_axi_wready == 1);
    rr::ut::clk(t);

    // -- Cycle 5: Slave is busy. The read waits --
    t->s_axi_wvalid = 0;
    t->s_axi_wlast = 0;
    t->avm_waitrequest = 1;
    t->eval();
    CHECK(t->avm_write == 0);
    CHECK(t->avm_read == 1);
    CHECK(t->s_axi_arready == 0);
    CHECK(t->s_axi_bvalid == 1);
    CHECK(t->s_axi_bid == 1);
    rr::ut::clk(t);

    // -- Cycle 6: Slave is free, the read is accepted --
    t->avm_waitrequest = 0;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_address == (0x300 >> 1));
    CHECK(t->avm_burstcount == 1);
    CHECK(t->s_axi_arready == 1);
    rr::ut::clk(t);

    delete t;
}

// ===================================================================
// Edge cases
// ===================================================================

TEST_CASE("round robin between read and write", "[VAxiToAvalonBridge]")
{
    VAxiToAvalonBridge* t = rr::ut::makeTop<VAxiToAvalonBridge>();
    initInputs(t);
    rr::ut::reset(t);

    // -- Cycle 0: Both channels request, read wins --
    t->s_axi_arvalid = 1;
    t->s_axi_arid = 1;
    t->s_axi_araddr = 0x100;
    t->s_axi_awvalid = 1;
    t->s_axi_awid = 2;
    t->s_axi_awaddr = 0x200;
    t->s_axi_wvalid = 1;
    t->s_axi_wdata = 0x1111;
    t->s_axi_wlast = 1;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_write == 0);
    CHECK(t->s_axi_arready == 1);
    CHECK(t->s_axi_awready == 0);
    CHECK(t->s_axi_wready == 0);
    rr::ut::clk(t);

    // -- Cycle 1: Next read is already waiting, but the write is served now --
    t->s_axi_arid = 3;
    t->s_axi_araddr = 0x300;
    t->avm_readdatavalid = 1;
    t->avm_readdata = 0xaaaa;
    t->eval();
    CHECK(t->avm_read == 0);
    CHECK(t->avm_write == 1);
    CHECK(t->avm_address == (0x200 >> 1));
    CHECK(t->s_axi_awready == 1);
    CHECK(t->s_axi_wready == 1);
    rr::ut::clk(t);

    // -- Cycle 2: Both channels request again, read wins --
    t->s_axi_awid = 4;
    t->s_axi_awaddr = 0x400;
    t->s_axi_wdata = 0x2222;
    t->avm_readdatavalid = 0;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_write == 0);
    CHECK(t->avm_address == (0x300 >> 1));
    CHECK(t->s_axi_arready == 1);
    rr::ut::clk(t);

    // -- Cycle 3: Write wins --
    t->s_axi_arvalid = 0;
    t->avm_readdatavalid = 1;
    t->avm_readdata = 0xbbbb;
    t->eval();
    CHECK(t->avm_read == 0);
    CHECK(t->avm_write == 1);
    CHECK(t->avm_address == (0x400 >> 1));
    CHECK(t->avm_writedata == 0x2222);
    rr::ut::clk(t);

    delete t;
}

TEST_CASE("pending B response blocks writes but not reads", "[VAxiToAvalonBridge]")
{
    VAxiToAvalonBridge* t = rr::ut::makeTop<VAxiToAvalonBridge>();
    initInputs(t);
    rr::ut::reset(t);

    // -- Cycle 0: First write --
    t->s_axi_bready = 0;
    t->s_axi_awvalid = 1;
    t->s_axi_awid = 1;
    t->s_axi_awaddr = 0x100;
    t->s_axi_wvalid = 1;
    t->s_axi_wdata = 0x1111;
    t->s_axi_wlast = 1;
    t->eval();
    CHECK(t->avm_write == 1);
    rr::ut::clk(t);

    // -- Cycle 1: B is pending. The second write is blocked, the read is not --
    t->s_axi_awid = 2;
    t->s_axi_awaddr = 0x200;
    t->s_axi_wdata = 0x2222;
    t->s_axi_arvalid = 1;
    t->s_axi_arid = 3;
    t->s_axi_araddr = 0x300;
    t->eval();
    CHECK(t->s_axi_bvalid == 1);
    CHECK(t->s_axi_bid == 1);
    CHECK(t->avm_write == 0);
    CHECK(t->avm_read == 1);
    CHECK(t->s_axi_awready == 0);
    CHECK(t->s_axi_arready == 1);
    rr::ut::clk(t);

    // -- Cycle 2 --
    t->s_axi_arvalid = 0;
    t->avm_readdatavalid = 1;
    t->avm_readdata = 0xaaaa;
    t->eval();
    CHECK(t->s_axi_bvalid == 1);
    CHECK(t->avm_write == 0);
    CHECK(t->avm_read == 0);
    rr::ut::clk(t);

    // -- Cycle 3: B is accepted, the write starts in the same cycle --
    t->avm_readdatavalid = 0;
    t->s_axi_bready = 1;
    t->eval();
    CHECK(t->s_axi_bvalid == 1);
    CHECK(t->avm_write == 1);
    CHECK(t->avm_address == (0x200 >> 1));
    CHECK(t->s_axi_awready == 1);
    rr::ut::clk(t);

    // -- Cycle 4 --
    t->s_axi_awvalid = 0;
    t->s_axi_wvalid = 0;
    t->s_axi_wlast = 0;
    t->eval();
    CHECK(t->s_axi_bvalid == 1);
    CHECK(t->s_axi_bid == 2);
    rr::ut::clk(t);

    delete t;
}

TEST_CASE("no data loss when rready stalls during a burst", "[VAxiToAvalonBridge]")
{
    VAxiToAvalonBridge* t = rr::ut::makeTop<VAxiToAvalonBridge>();
    initInputs(t);
    rr::ut::reset(t);
    const uint16_t data[] = { 0x1111, 0x2222, 0x3333, 0x4444 };

    // -- Cycle 0: Burst of 4 beats --
    t->s_axi_rready = 0;
    t->s_axi_arvalid = 1;
    t->s_axi_arid = 9;
    t->s_axi_araddr = 0x400;
    t->s_axi_arlen = 3;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_burstcount == 4);
    rr::ut::clk(t);

    // -- Cycle 1-4: Slave delivers all beats while rready is low --
    t->s_axi_arvalid = 0;
    t->avm_readdatavalid = 1;
    for (uint16_t d : data)
    {
        t->avm_readdata = d;
        rr::ut::clk(t);
    }
    t->avm_readdatavalid = 0;

    // -- Cycle 5-8: Beats are read from the FIFO --
    t->s_axi_rready = 1;
    for (size_t i = 0; i < 4; i++)
    {
        t->eval();
        CHECK(t->s_axi_rvalid == 1);
        CHECK(t->s_axi_rid == 9);
        CHECK(t->s_axi_rdata == data[i]);
        CHECK(t->s_axi_rlast == (i == 3));
        rr::ut::clk(t);
    }
    t->eval();
    CHECK(t->s_axi_rvalid == 0);

    delete t;
}

// Second read is issued after the first one delivered data. A third read has to wait until the second one delivers data.
TEST_CASE("two reads in flight", "[VAxiToAvalonBridge]")
{
    VAxiToAvalonBridge* t = rr::ut::makeTop<VAxiToAvalonBridge>();
    initInputs(t);
    rr::ut::reset(t);

    // -- Cycle 0: First read --
    t->s_axi_arvalid = 1;
    t->s_axi_arid = 1;
    t->s_axi_araddr = 0x100;
    t->s_axi_arlen = 2;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_burstcount == 3);
    rr::ut::clk(t);

    // -- Cycle 1: Second read waits --
    t->s_axi_arid = 2;
    t->s_axi_araddr = 0x200;
    t->s_axi_arlen = 1;
    t->eval();
    CHECK(t->avm_read == 0);
    rr::ut::clk(t);

    // -- Cycle 2: First beat of the first read --
    t->avm_readdatavalid = 1;
    t->avm_readdata = 0xa0;
    t->eval();
    CHECK(t->avm_read == 0);
    rr::ut::clk(t);

    // -- Cycle 3: Second read is issued while the first one is still running --
    t->avm_readdata = 0xa1;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_address == (0x200 >> 1));
    CHECK(t->avm_burstcount == 2);
    CHECK(t->s_axi_arready == 1);
    CHECK(t->s_axi_rid == 1);
    CHECK(t->s_axi_rdata == 0xa0);
    CHECK(t->s_axi_rlast == 0);
    rr::ut::clk(t);

    // -- Cycle 4: Last beat of the first read, the third read waits --
    t->s_axi_arid = 3;
    t->s_axi_araddr = 0x300;
    t->s_axi_arlen = 0;
    t->avm_readdata = 0xa2;
    t->eval();
    CHECK(t->avm_read == 0);
    CHECK(t->s_axi_rid == 1);
    CHECK(t->s_axi_rdata == 0xa1);
    CHECK(t->s_axi_rlast == 0);
    rr::ut::clk(t);

    // -- Cycle 5: First beat of the second read, the third read still waits --
    t->avm_readdata = 0xb0;
    t->eval();
    CHECK(t->avm_read == 0);
    CHECK(t->s_axi_rid == 1);
    CHECK(t->s_axi_rdata == 0xa2);
    CHECK(t->s_axi_rlast == 1);
    rr::ut::clk(t);

    // -- Cycle 6: Last beat of the second read, the third read is issued --
    t->avm_readdata = 0xb1;
    t->eval();
    CHECK(t->avm_read == 1);
    CHECK(t->avm_address == (0x300 >> 1));
    CHECK(t->avm_burstcount == 1);
    CHECK(t->s_axi_rid == 2);
    CHECK(t->s_axi_rdata == 0xb0);
    CHECK(t->s_axi_rlast == 0);
    rr::ut::clk(t);

    // -- Cycle 7: Beat of the third read --
    t->s_axi_arvalid = 0;
    t->avm_readdata = 0xc0;
    t->eval();
    CHECK(t->s_axi_rid == 2);
    CHECK(t->s_axi_rdata == 0xb1);
    CHECK(t->s_axi_rlast == 1);
    rr::ut::clk(t);

    // -- Cycle 8 --
    t->avm_readdatavalid = 0;
    t->eval();
    CHECK(t->s_axi_rid == 3);
    CHECK(t->s_axi_rdata == 0xc0);
    CHECK(t->s_axi_rlast == 1);
    rr::ut::clk(t);

    delete t;
}
