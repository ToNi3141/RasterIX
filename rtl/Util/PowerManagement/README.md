# Optional RasterIX clock-gating reference

This is the clock-management logic used in the XACP ZZ9000 firmware
XX19g-PM-RIX+, contributed in connection with RasterIX issue #123.
It is an optional reference for integration at the system boundary, not a
change to the default RasterIX build or a claim that the current upstream core
already exposes a sufficient idle signal.

## Modules

- `rix_pm_controller.sv`: always-clocked park/wake state machine.
- `rix_pm_gpu_agent.sv`: gated-domain liveness, idle and park acknowledgement,
  plus a wake token echo.
- `rix_pm_axi_guard.sv`: transparent AXI4 isolation and global outstanding
  transaction monitor. It counts AR/RLAST, AW/B and WLAST/B separately, tracks a
  partial W burst, and checks raw channel activity. W data may precede AW.
  It is not a buffer, protocol checker, or per-ID transaction tracker.

The controller first waits for consecutive quiet cycles with command ingress
and AXI open, then closes command ingress and waits for a new gated-domain
park acknowledgement. Only after confirmed quiescence does it isolate AXI;
it waits another guard interval before lowering the registered clock enable.
A new command offer or explicit ON request cancels parking or wakes the GPU.
Wake requires a fresh token echo from the GPU domain and withdrawal of the
park acknowledgement before reopening the gates. A boot or wake failure keeps
the clock running with command ingress quarantined; coordinated reset is
required for recovery.

## Integration requirements

- Keep the controller and command FIFO on the ungated clock. The GPU clock
  must be derived from the same clock source using a dedicated glitch-free
  clock-control primitive. The ZZ9000 implementation uses a Xilinx BUFGCTRL
  with a registered CE. Do not synthesize the behavioral simulation clock
  gate. These modules assume related, timed clocks; they are not an
  asynchronous clock-domain-crossing solution. Check setup/hold, including
  clock enable and all paths between the domains, in the actual design.
- Keep the raw FIFO valid visible to the controller even when the command
  gate is closed. Retain the command and its sidebands in the FIFO until
  accepted; qualify both VALID and READY at the boundary with cmd_open.
  Account for any other command/response endpoints and side effects.
- Supply a real core_idle predicate that guarantees all work is complete,
  including command processing, pipeline and memory activity, pending
  framebuffer operations, and any delayed internal work that can issue
  further requests. A low performance-busy flag or absence of an AXI VALID
  by itself is insufficient. Leave qualified low until this contract is
  implemented and verified for the particular core configuration.
- Monitor and isolate every AXI channel crossing the gated boundary. The
  guard requires legal AXI transactions, sufficient counter capacity, and
  coordinated reset of all participants. Include every payload sideband
  in the packed channel buses. Do not isolate outstanding transactions;
  a raw VALID at the isolated boundary is a fault, not a request to discard.
- Connect the agent to the actual gated GPU clock. Its reset synchronizer
  releases agent state after real clock edges. Clock parking preserves core
  state; it does not require resetting the renderer on each wake. Use
  coordinated global reset for fault recovery and time the reset paths.
- The policy generating request_off/request_on (including the idle timeout
  and manual selection) is separate from the safety sequence. Choose
  TIMEOUT_CYCLES for the always-on clock and set an application-appropriate
  idle delay.

## Regression fixtures

`test/` contains the original XACP standalone register-wrapper fixture and
its two testbenches. This preserves the reproducible regression used for the
released hardware logic. The XACP-specific register addresses are restricted
to this fixture; the three reusable modules do not depend on them.

The wrapper exercises the AXI guard as a control-only monitor; the production
board wrapper gates payload and handshake signals separately. These tests do
not establish full-payload AXI coverage or validate a new core integration.
The gate is modeled by sampling its enable on the falling edge; physical
clock-buffer timing must be checked separately.

From this directory, with Vivado XSim available:

```sh
xvlog -sv rix_pm_controller.sv rix_pm_axi_guard.sv rix_pm_gpu_agent.sv \
  test/xacp_sysctrl.v test/tb_pm_a2_gate.sv test/tb_pm_auto.sv
xelab tb_pm_a2_gate -s tb_pm_a2_gate_snapshot
xsim tb_pm_a2_gate_snapshot -runall
xelab tb_pm_auto -s tb_pm_auto_snapshot
xsim tb_pm_auto_snapshot -runall
```

The XACP regression run on 2026-12-15 (Vivado 2025.2) passed
`PASS_PM_A2_GATE_MODEL`, `PASS_LEGACY_GATE_IN_AUTO_BUILD`,
`PASS_PM_AUTO_PIPE_RACES` and `PASS_PM_AUTO_POLICY`. The contributed RTL
logic and test fixtures match that run, apart from comments and line endings.
That run has not been repeated against the current upstream RasterIX core.
The optional reference is offered for discussion of a proper upstream
idle/quiescence contract and additional integration tests.

## Hardware result

The approach is in the released [XX19g-PM-RIX+ firmware][release] and was
tested on real ZZ9000 hardware. In an earlier development measurement on
a densely populated Amiga 4000 with limited airflow, the ARM remained at
666 MHz, the RasterIX clock was 100 MHz when enabled, and the renderer was
idle. The Zynq-to-case-interior temperature difference was approximately
24.00 degrees C with the RasterIX clock running and 20.35 degrees C with
it parked: an improvement of about 4 degrees C on this particular machine.
See the [thermal report][thermal] for the measurement context. This is a
temperature measurement, not an electrical-power measurement or a universal
temperature reduction. No voltage or active-rendering clock frequency
change is involved.

[release]: https://github.com/Xanxi-Amiga/XACP-ZZ9000/releases/tag/XX19g-PM-RIX%2B
[thermal]: https://github.com/Xanxi-Amiga/XACP-ZZ9000/blob/main/docs/XX19g-PM-RIX%2B/THERMAL_REPORT.md
