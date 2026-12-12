// RasterIX
// https://github.com/ToNi3141/RasterIX
// Copyright (c) 2023 ToNi3141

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
#include "VFrameStreamingCore.h"
#include <memory>

namespace
{
constexpr uint32_t BURST_BEATS = 16;
constexpr uint32_t ADDRESS = 0x80000000;

void reset(VFrameStreamingCore& t)
{
    t.resetn = 0;
    t.s_st0_axis_tvalid = 0;
    t.s_st1_axis_tvalid = 0;
    t.m_st0_axis_tready = 0;
    t.m_st1_axis_tready = 0;
    t.m_mem_axi_awready = 0;
    t.m_mem_axi_wready = 0;
    t.m_mem_axi_bvalid = 0;
    t.m_mem_axi_arready = 0;
    t.m_mem_axi_rvalid = 0;

    // Reset clears the FIFO and returns the command parser to its start state.
    rr::ut::clk(&t);
    REQUIRE_FALSE(t.idle);

    t.resetn = 1;
    // The core leaves reset and becomes ready for a command.
    rr::ut::clk(&t);
    REQUIRE(t.idle);
}

void command(VFrameStreamingCore& t, uint32_t source, uint32_t dest, uint32_t beats)
{
    t.s_st0_axis_tdata = (dest << 30) | (source << 28) | (beats * 4);
    t.s_st0_axis_tvalid = 1;
    t.eval();
    REQUIRE(t.s_st0_axis_tready);
    REQUIRE_FALSE(t.m_mem_axi_awvalid);
    REQUIRE_FALSE(t.m_mem_axi_arvalid);

    // The command beat selects the source, destination, and transfer length.
    rr::ut::clk(&t);

    t.s_st0_axis_tdata = ADDRESS;
    t.eval();
    REQUIRE(t.s_st0_axis_tready);
    REQUIRE_FALSE(t.m_mem_axi_awvalid);
    REQUIRE_FALSE(t.m_mem_axi_arvalid);

    // The address beat starts the selected stream operation.
    rr::ut::clk(&t);

    t.s_st0_axis_tvalid = 0;
    t.eval();
    REQUIRE_FALSE(t.idle);
}
}

TEST_CASE("Stream FIFO preserves data and tlast under backpressure", "[Stream]")
{
    std::unique_ptr<VFrameStreamingCore> top(rr::ut::makeTop<VFrameStreamingCore>());
    auto& t = *top;
    reset(t);
    command(t, 2, 1, 3);

    t.m_st0_axis_tready = 0;
    for (uint32_t beat = 0; beat < 3; ++beat)
    {
        t.s_st1_axis_tdata = 0x100 + beat;
        t.s_st1_axis_tvalid = 1;
        t.eval();
        REQUIRE(t.s_st1_axis_tready);
        REQUIRE_FALSE(t.m_mem_axi_awvalid);
        REQUIRE_FALSE(t.m_mem_axi_arvalid);
        if (beat == 0)
        {
            REQUIRE_FALSE(t.m_st0_axis_tvalid);
        }
        else
        {
            REQUIRE(t.m_st0_axis_tvalid);
            REQUIRE(t.m_st0_axis_tdata == 0x100);
            REQUIRE_FALSE(t.m_st0_axis_tlast);
        }

        // Buffer one input beat while the output is stalled.
        rr::ut::clk(&t);
    }
    t.s_st1_axis_tvalid = 0;

    t.eval();
    REQUIRE(t.m_st0_axis_tvalid);
    REQUIRE(t.m_st0_axis_tdata == 0x100);
    REQUIRE_FALSE(t.m_st0_axis_tlast);

    // One stalled cycle must hold the first output beat unchanged.
    rr::ut::clk(&t);
    t.eval();
    REQUIRE(t.m_st0_axis_tvalid);
    REQUIRE(t.m_st0_axis_tdata == 0x100);

    t.m_st0_axis_tready = 1;
    for (uint32_t beat = 0; beat < 3; ++beat)
    {
        t.eval();
        REQUIRE(t.m_st0_axis_tvalid);
        REQUIRE(t.m_st0_axis_tdata == 0x100 + beat);
        REQUIRE(t.m_st0_axis_tlast == (beat == 2));

        // Consume this output beat in order.
        rr::ut::clk(&t);
    }
    t.eval();
    REQUIRE_FALSE(t.m_st0_axis_tvalid);

    // The core observes that the FIFO is empty and leaves STREAM.
    rr::ut::clk(&t);
    REQUIRE_FALSE(t.idle);

    // The IDLE state advances back to COMMAND.
    rr::ut::clk(&t);
    t.eval();
    REQUIRE(t.idle);
}

TEST_CASE("Writes wait for a full burst and serialize AW requests", "[Memory]")
{
    std::unique_ptr<VFrameStreamingCore> top(rr::ut::makeTop<VFrameStreamingCore>());
    auto& t = *top;
    reset(t);
    command(t, 1, 3, 2 * BURST_BEATS);

    t.m_mem_axi_awready = 0;
    t.m_mem_axi_wready = 0;

    for (uint32_t beat = 0; beat < BURST_BEATS - 1; ++beat)
    {
        t.s_st0_axis_tdata = beat;
        t.s_st0_axis_tvalid = 1;
        t.eval();
        REQUIRE(t.s_st0_axis_tready);
        REQUIRE_FALSE(t.m_mem_axi_awvalid);
        REQUIRE_FALSE(t.m_mem_axi_wvalid);

        // Fewer than 16 buffered beats cannot start a memory write.
        rr::ut::clk(&t);
    }
    t.s_st0_axis_tvalid = 0;
    t.eval();
    REQUIRE_FALSE(t.m_mem_axi_awvalid);
    REQUIRE_FALSE(t.m_mem_axi_wvalid);

    // The source pauses with the FIFO still one beat short of a burst.
    rr::ut::clk(&t);
    t.eval();
    REQUIRE_FALSE(t.m_mem_axi_awvalid);
    REQUIRE_FALSE(t.m_mem_axi_wvalid);

    t.s_st0_axis_tdata = BURST_BEATS - 1;
    t.s_st0_axis_tvalid = 1;
    t.eval();
    REQUIRE(t.s_st0_axis_tready);

    // The sixteenth beat fills the first write burst.
    rr::ut::clk(&t);
    t.s_st0_axis_tvalid = 0;
    t.eval();
    REQUIRE(t.m_mem_axi_awvalid);
    REQUIRE(t.m_mem_axi_awaddr == ADDRESS);
    REQUIRE(t.m_mem_axi_awlen == BURST_BEATS - 1);
    REQUIRE_FALSE(t.m_mem_axi_wvalid);

    for (uint32_t stall = 0; stall < 2; ++stall)
    {
        t.eval();
        REQUIRE(t.m_mem_axi_awvalid);
        REQUIRE(t.m_mem_axi_awaddr == ADDRESS);
        REQUIRE_FALSE(t.m_mem_axi_wvalid);

        // AWREADY is low, so the first address request remains pending.
        rr::ut::clk(&t);
    }

    t.m_mem_axi_awready = 1;
    t.eval();
    REQUIRE(t.m_mem_axi_awvalid);

    // Accept the first write address.
    rr::ut::clk(&t);
    t.m_mem_axi_awready = 0;
    t.eval();
    REQUIRE(t.m_mem_axi_wvalid);
    REQUIRE(t.m_mem_axi_wdata == 0);
    REQUIRE_FALSE(t.m_mem_axi_wlast);

    for (uint32_t beat = BURST_BEATS; beat < 2 * BURST_BEATS; ++beat)
    {
        t.s_st0_axis_tdata = beat;
        t.s_st0_axis_tvalid = 1;
        t.eval();
        REQUIRE(t.s_st0_axis_tready);
        REQUIRE_FALSE(t.m_mem_axi_awvalid);
        REQUIRE(t.m_mem_axi_wvalid);
        REQUIRE(t.m_mem_axi_wdata == 0);
        REQUIRE_FALSE(t.m_mem_axi_wlast);

        // Buffer the next burst while the first W burst is stalled.
        rr::ut::clk(&t);
    }
    t.s_st0_axis_tvalid = 0;
    t.m_mem_axi_wready = 1;

    for (uint32_t beat = 0; beat < BURST_BEATS; ++beat)
    {
        t.eval();
        REQUIRE(t.m_mem_axi_wvalid);
        REQUIRE(t.m_mem_axi_wdata == beat);
        REQUIRE(t.m_mem_axi_wlast == (beat == BURST_BEATS - 1));
        REQUIRE_FALSE(t.m_mem_axi_awvalid);

        // Complete one W beat; AW2 must wait until the entire burst is sent.
        rr::ut::clk(&t);
    }

    t.m_mem_axi_wready = 0;
    t.eval();
    REQUIRE(t.m_mem_axi_awvalid);
    REQUIRE(t.m_mem_axi_awaddr == ADDRESS + 64);
    REQUIRE_FALSE(t.m_mem_axi_wvalid);

    t.m_mem_axi_awready = 1;
    t.eval();
    REQUIRE(t.m_mem_axi_awvalid);

    // Accept the second AW without waiting for the first B response.
    rr::ut::clk(&t);
    t.m_mem_axi_awready = 0;
    t.m_mem_axi_wready = 1;

    for (uint32_t beat = BURST_BEATS; beat < 2 * BURST_BEATS; ++beat)
    {
        t.eval();
        REQUIRE(t.m_mem_axi_wvalid);
        REQUIRE(t.m_mem_axi_wdata == beat);
        REQUIRE(t.m_mem_axi_wlast == (beat == 2 * BURST_BEATS - 1));
        REQUIRE_FALSE(t.m_mem_axi_awvalid);

        // Complete one W beat of the second burst.
        rr::ut::clk(&t);
    }

    t.m_mem_axi_wready = 0;
    t.eval();
    REQUIRE_FALSE(t.m_mem_axi_wvalid);
    REQUIRE_FALSE(t.idle);

    t.m_mem_axi_bvalid = 1;
    t.eval();
    REQUIRE(t.m_mem_axi_bready);
    REQUIRE_FALSE(t.idle);

    // Return the first write response.
    rr::ut::clk(&t);
    t.m_mem_axi_bvalid = 0;
    t.eval();
    REQUIRE_FALSE(t.idle);

    // Return the second write response.
    t.m_mem_axi_bvalid = 1;
    rr::ut::clk(&t);
    t.m_mem_axi_bvalid = 0;

    // The response tracker clears after the final response.
    rr::ut::clk(&t);
    t.eval();
    REQUIRE(t.idle);
}

TEST_CASE("Reads wait for burst completion and FIFO space", "[Memory]")
{
    std::unique_ptr<VFrameStreamingCore> top(rr::ut::makeTop<VFrameStreamingCore>());
    auto& t = *top;
    reset(t);
    command(t, 3, 2, 5 * BURST_BEATS);
    t.m_mem_axi_arready = 1;
    t.m_st1_axis_tready = 0;

    t.eval();
    REQUIRE_FALSE(t.m_mem_axi_arvalid);

    // Start the address generator after the command and address beats.
    rr::ut::clk(&t);

    for (uint32_t burst = 0; burst < 4; ++burst)
    {
        t.eval();
        REQUIRE(t.m_mem_axi_arvalid);
        REQUIRE(t.m_mem_axi_araddr == ADDRESS + burst * 64);
        REQUIRE(t.m_mem_axi_arlen == BURST_BEATS - 1);
        REQUIRE_FALSE(t.m_mem_axi_rready);

        // Accept this read address before returning its data.
        rr::ut::clk(&t);

        for (uint32_t beat = 0; beat < BURST_BEATS; ++beat)
        {
            t.m_mem_axi_rvalid = 1;
            t.m_mem_axi_rdata = burst * BURST_BEATS + beat;
            t.m_mem_axi_rlast = beat == BURST_BEATS - 1;
            t.eval();
            REQUIRE(t.m_mem_axi_rready);
            REQUIRE_FALSE(t.m_mem_axi_arvalid);
            if (burst == 0 && beat == 0)
            {
                REQUIRE_FALSE(t.m_st1_axis_tvalid);
            }
            else
            {
                REQUIRE(t.m_st1_axis_tvalid);
                REQUIRE(t.m_st1_axis_tdata == 0);
                REQUIRE_FALSE(t.m_st1_axis_tlast);
            }

            // Accept one R beat; no next AR is issued during this burst.
            rr::ut::clk(&t);
        }
        t.m_mem_axi_rvalid = 0;
        t.eval();
        if (burst < 3)
            REQUIRE(t.m_mem_axi_arvalid);
        else
        {
            REQUIRE_FALSE(t.m_mem_axi_arvalid);
            REQUIRE_FALSE(t.m_mem_axi_rready);
        }
    }

    for (uint32_t cycle = 0; cycle < 2; ++cycle)
    {
        t.eval();
        REQUIRE_FALSE(t.m_mem_axi_arvalid);
        REQUIRE_FALSE(t.m_mem_axi_rready);
        REQUIRE(t.m_st1_axis_tvalid);
        REQUIRE(t.m_st1_axis_tdata == 0);

        // The FIFO is full, so the fifth read request remains blocked.
        rr::ut::clk(&t);
    }

    t.m_st1_axis_tready = 1;
    for (uint32_t beat = 0; beat < BURST_BEATS; ++beat)
    {
        t.eval();
        REQUIRE(t.m_st1_axis_tvalid);
        REQUIRE(t.m_st1_axis_tdata == beat);
        REQUIRE_FALSE(t.m_st1_axis_tlast);
        REQUIRE_FALSE(t.m_mem_axi_arvalid);

        // Consuming one burst creates room for the fifth read.
        rr::ut::clk(&t);
    }

    t.m_st1_axis_tready = 0;
    t.eval();
    REQUIRE(t.m_mem_axi_arvalid);
    REQUIRE(t.m_mem_axi_araddr == ADDRESS + 4 * 64);
    t.m_mem_axi_arready = 1;

    // Accept the fifth read address while holding the next stream beat.
    rr::ut::clk(&t);
    t.m_mem_axi_arready = 0;
    t.m_st1_axis_tready = 1;

    for (uint32_t beat = 0; beat < BURST_BEATS; ++beat)
    {
        t.m_mem_axi_rvalid = 1;
        t.m_mem_axi_rdata = 4 * BURST_BEATS + beat;
        t.m_mem_axi_rlast = beat == BURST_BEATS - 1;
        t.eval();
        REQUIRE(t.m_mem_axi_rready);
        REQUIRE_FALSE(t.m_mem_axi_arvalid);
        REQUIRE(t.m_st1_axis_tvalid);
        REQUIRE(t.m_st1_axis_tdata == BURST_BEATS + beat);
        REQUIRE_FALSE(t.m_st1_axis_tlast);

        // Accept one R beat while forwarding the next buffered stream beat.
        rr::ut::clk(&t);
    }
    t.m_mem_axi_rvalid = 0;

    for (uint32_t beat = 2 * BURST_BEATS; beat < 5 * BURST_BEATS; ++beat)
    {
        t.eval();
        REQUIRE(t.m_st1_axis_tvalid);
        REQUIRE(t.m_st1_axis_tdata == beat);
        REQUIRE(t.m_st1_axis_tlast == (beat == 5 * BURST_BEATS - 1));
        REQUIRE_FALSE(t.m_mem_axi_rready);
        REQUIRE_FALSE(t.m_mem_axi_arvalid);

        // Drain the remaining FIFO data in order.
        rr::ut::clk(&t);
    }

    t.eval();
    REQUIRE_FALSE(t.m_st1_axis_tvalid);
    REQUIRE_FALSE(t.m_mem_axi_rready);

    // The empty stream completes and returns to command-ready.
    rr::ut::clk(&t);
    REQUIRE_FALSE(t.idle);

    // The IDLE state advances back to COMMAND.
    rr::ut::clk(&t);
    t.eval();
    REQUIRE(t.idle);
}

TEST_CASE("Internal value can be stored and replayed", "[Stream]")
{
    std::unique_ptr<VFrameStreamingCore> top(rr::ut::makeTop<VFrameStreamingCore>());
    auto& t = *top;
    reset(t);

    command(t, 1, 0, 1);
    t.s_st0_axis_tdata = 0xaa00ff55;
    t.s_st0_axis_tvalid = 1;
    t.eval();
    REQUIRE(t.s_st0_axis_tready);

    // Store one source beat in the internal channel.
    rr::ut::clk(&t);
    t.s_st0_axis_tvalid = 0;

    // The core forwards the buffered value into the internal register.
    rr::ut::clk(&t);

    t.eval();
    REQUIRE_FALSE(t.m_st0_axis_tvalid);
    REQUIRE_FALSE(t.m_st1_axis_tvalid);

    // The core observes the empty FIFO and leaves STREAM.
    rr::ut::clk(&t);

    t.eval();
    REQUIRE_FALSE(t.idle);

    // The IDLE state advances back to COMMAND.
    rr::ut::clk(&t);
    t.eval();
    REQUIRE(t.idle);

    command(t, 0, 2, 1);
    t.m_st1_axis_tready = 0;

    // The internal channel supplies its saved value to the shared FIFO.
    rr::ut::clk(&t);
    t.eval();
    REQUIRE(t.m_st1_axis_tvalid);
    REQUIRE(t.m_st1_axis_tdata == 0xaa00ff55);
    REQUIRE(t.m_st1_axis_tlast);

    // A stalled output keeps the saved value stable.
    rr::ut::clk(&t);
    t.eval();
    REQUIRE(t.m_st1_axis_tvalid);
    REQUIRE(t.m_st1_axis_tdata == 0xaa00ff55);

    t.m_st1_axis_tready = 1;
    t.eval();
    REQUIRE(t.m_st1_axis_tvalid);
    REQUIRE(t.m_st1_axis_tlast);

    // Consume the replayed value.
    rr::ut::clk(&t);
    t.eval();
    REQUIRE_FALSE(t.m_st1_axis_tvalid);

    // The core observes the empty FIFO and leaves STREAM.
    rr::ut::clk(&t);

    t.eval();
    REQUIRE_FALSE(t.idle);

    // The IDLE state advances back to COMMAND.
    rr::ut::clk(&t);
    t.eval();
    REQUIRE(t.idle);
}

TEST_CASE("Reset discards buffered payload", "[Memory]")
{
    std::unique_ptr<VFrameStreamingCore> top(rr::ut::makeTop<VFrameStreamingCore>());
    auto& t = *top;
    reset(t);

    command(t, 1, 1, 2);
    t.s_st0_axis_tdata = 99;
    t.s_st0_axis_tvalid = 1;
    t.eval();
    REQUIRE(t.s_st0_axis_tready);

    // Buffer one beat while the destination is stalled.
    rr::ut::clk(&t);
    t.s_st0_axis_tvalid = 0;
    t.eval();
    REQUIRE(t.m_st0_axis_tvalid);
    REQUIRE(t.m_st0_axis_tdata == 99);

    // Reset discards the buffered beat and cancels the command.
    reset(t);
    t.eval();
    REQUIRE_FALSE(t.m_st0_axis_tvalid);
    REQUIRE_FALSE(t.m_mem_axi_awvalid);
    REQUIRE_FALSE(t.m_mem_axi_arvalid);

    command(t, 1, 1, 1);
    t.s_st0_axis_tdata = 42;
    t.s_st0_axis_tvalid = 1;
    t.eval();
    REQUIRE(t.s_st0_axis_tready);

    // The new command accepts its first and final beat.
    rr::ut::clk(&t);
    t.s_st0_axis_tvalid = 0;
    t.eval();
    REQUIRE(t.m_st0_axis_tvalid);
    REQUIRE(t.m_st0_axis_tdata == 42);
    REQUIRE(t.m_st0_axis_tlast);

    t.m_st0_axis_tready = 1;
    t.eval();
    REQUIRE(t.m_st0_axis_tvalid);

    // Consume the new command's output beat.
    rr::ut::clk(&t);
    t.eval();
    REQUIRE_FALSE(t.m_st0_axis_tvalid);

    // The core observes the empty FIFO and leaves STREAM.
    rr::ut::clk(&t);

    t.eval();
    REQUIRE_FALSE(t.idle);

    // The IDLE state advances back to COMMAND.
    rr::ut::clk(&t);
    t.eval();
    REQUIRE(t.idle);
}
