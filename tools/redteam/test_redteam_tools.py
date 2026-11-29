# SPDX-License-Identifier: Apache-2.0
# Copyright 2024-2026 LastState Contributors
# tools/redteam/test_redteam_tools.py
#
# Self-checks for the red-team simulation tooling.
#
# Heap-free, bounded, deterministic.

import contextlib
import io
import json
import os
import pathlib
import re
import sys
import tempfile
import time
import unittest
from unittest import mock

from .check_project import _scan_text, hygiene_result, hygiene_scan
from .report import Result, summary
from .runner import CommandResult, run_cmd
from .sim_crypto import classify_crypto
from .sim_lep import classify_lep, encrypted_envelope, find_harness
from .sim_replay import classify_replay
from .sim_storage import classify_storage
from .sim_transport import classify_transport
from .ui import UI, RowUI, _ANSI_RE, adaptive_workers, heavy_timeout
from .sim_lep import FLAG_AUTHENTICATED, FLAG_AEAD, FLAG_ENCRYPTED, FLAG_TRUNCATED
from .sim_lep import KNOWN_FLAGS, MAX_ASSIGNED_TLV, MAX_EVENT_SIZE


def fake_stage(index, delay):
    """Return a stage callable that sleeps, then reports a single PASS."""

    def stage(ui, harness, timeout_s):
        time.sleep(delay)
        return [Result(f"s{index}", "PASS", "")]

    return stage


class CoreTest(unittest.TestCase):
    def test_json_ui_emits_no_ansi(self):
        ui = UI(json=True)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            ui.ok("done")
        self.assertNotIn("\x1b[", out.getvalue())
        self.assertIn("◆", out.getvalue())

    def test_summary_counts_statuses(self):
        results = [Result("a", "PASS", ""), Result("b", "FAIL", "x"), Result("c", "SKIP", "no tool")]
        self.assertEqual(summary(results), {"pass": 1, "fail": 1, "skip": 1})

    def test_unavailable_harness_is_skipped_not_passed(self):
        results = [Result("lep", "SKIP", "harness not built")]
        self.assertEqual(summary(results)["skip"], 1)
        self.assertEqual(summary(results)["pass"], 0)

    def test_runner_timeout_is_recorded_not_raised(self):
        r = run_cmd([sys.executable, "-c", "import time; time.sleep(5)"], timeout_s=1)
        self.assertTrue(r.timed_out)
        self.assertNotEqual(r.rc, 0)

    def test_heavy_timeout_raises_default_for_cold_builds(self):
        self.assertEqual(heavy_timeout(30), 300.0)
        self.assertEqual(heavy_timeout(600), 600.0)

    def test_adaptive_workers_bounds_and_memory(self):
        with mock.patch("tools.redteam.ui.os.cpu_count", return_value=16), \
             mock.patch("tools.redteam.ui.available_memory_bytes", return_value=8 * 1024**3):
            self.assertEqual(adaptive_workers(), 6)
        with mock.patch("tools.redteam.ui.os.cpu_count", return_value=2), \
             mock.patch("tools.redteam.ui.available_memory_bytes", return_value=8 * 1024**3):
            self.assertEqual(adaptive_workers(), 2)
        with mock.patch("tools.redteam.ui.os.cpu_count", return_value=16), \
             mock.patch("tools.redteam.ui.available_memory_bytes", return_value=256 * 1024**2):
            self.assertEqual(adaptive_workers(), 2)

    def test_lep_rejects_bad_magic(self):
        case = classify_lep(b"XXXX" + b"\0" * 32)
        self.assertIn(case.expected, {"EINVAL", "EAUTH", "ECORRUPT"})

    def test_crypto_tampered_tag_is_eauth(self):
        self.assertEqual(classify_crypto("tag-flip").expected, "EAUTH")

    def test_replay_duplicate_is_eauth(self):
        self.assertEqual(classify_replay("duplicate").expected, "EAUTH")

    def test_torn_write_keeps_last_committed_image(self):
        self.assertEqual(classify_storage("torn-commit").expected, "OK")
        self.assertTrue(classify_storage("torn-commit").detail_host_model)

    def test_reentrant_send_is_e_busy(self):
        self.assertEqual(classify_transport("reentrant-send").expected, "EBUSY")

    def test_transport_expectations_cover_all_cases(self):
        expected = {name: classify_transport(name).expected for name in (
            "raw-deframe", "cobs-deframe", "latch-stream-deframe", "truncated-frame",
            "oversized-length", "lsak-valid", "lsak-tampered", "duplicate-fragment",
            "conflicting-fragment", "reentrant-send",
        )}
        self.assertEqual(expected, {
            "raw-deframe": "ECORRUPT",
            "cobs-deframe": "ECORRUPT",
            "latch-stream-deframe": "OK",
            "truncated-frame": "ECORRUPT",
            "oversized-length": "ENOSPACE",
            "lsak-valid": "OK",
            "lsak-tampered": "ECORRUPT",
            "duplicate-fragment": "OK",
            "conflicting-fragment": "ECORRUPT",
            "reentrant-send": "EBUSY",
        })
        for name in expected:
            self.assertTrue(classify_transport(name).detail_host_model)

    def test_crypto_expectations_cover_all_cases(self):
        expected = {name: classify_crypto(name).expected for name in (
            "verify-only", "tag-flip", "wrong-key-id", "nonce-reuse",
            "legacy-hmac", "legacy-hmac-tampered", "plaintext",
        )}
        self.assertEqual(expected, {
            "verify-only": "OK",
            "tag-flip": "EAUTH",
            "wrong-key-id": "EAUTH",
            "nonce-reuse": "EAUTH",
            "legacy-hmac": "OK",
            "legacy-hmac-tampered": "EAUTH",
            "plaintext": "EAUTH",
        })

    def test_replay_expectations_cover_all_cases(self):
        expected = {name: classify_replay(name).expected for name in (
            "fresh", "duplicate", "out-of-order", "wraparound",
        )}
        self.assertEqual(expected, {
            "fresh": "OK", "duplicate": "EAUTH", "out-of-order": "EAUTH", "wraparound": "OK",
        })

    def test_storage_expectations_cover_all_cases(self):
        expected = {name: classify_storage(name).expected for name in (
            "torn-commit", "crc-corruption", "missing-commit-marker",
            "corrupted-wear-candidate", "mirror-fallback", "spool-cap-rejection",
            "secure-nonce-reuse", "powerfail-seal-cfsr",
        )}
        self.assertEqual(expected, {
            "torn-commit": "OK",
            "crc-corruption": "OK",
            "missing-commit-marker": "OK",
            "corrupted-wear-candidate": "OK",
            "mirror-fallback": "OK",
            "spool-cap-rejection": "ENOSPACE",
            "secure-nonce-reuse": "EAUTH",
            "powerfail-seal-cfsr": "OK",
        })
        for name in expected:
            self.assertTrue(classify_storage(name).detail_host_model)

    def _run_harness_mode(self, mode, data):
        path = find_harness(os.environ.get("LATCH_REDTEAM_HARNESS"))
        if path is None:
            self.skipTest("harness not built")
        with tempfile.TemporaryDirectory() as directory:
            input_path = os.path.join(directory, "case.txt")
            with open(input_path, "wb") as stream:
                stream.write(data)
            return run_cmd([path, mode, input_path], timeout_s=10)

    def test_harness_crypto_kat_verify_only_is_ok(self):
        r = self._run_harness_mode("crypto-kat", b"verify-only")
        self.assertEqual(r.rc, 0, r.stderr)
        self.assertIn("RESULT OK", r.stdout)

    def test_harness_crypto_kat_tag_flip_is_eauth(self):
        r = self._run_harness_mode("crypto-kat", b"tag-flip")
        self.assertEqual(r.rc, 0, r.stderr)
        self.assertIn("RESULT EAUTH", r.stdout)

    def test_harness_replay_duplicate_is_eauth(self):
        r = self._run_harness_mode("replay", b"5 5")
        self.assertEqual(r.rc, 0, r.stderr)
        self.assertIn("RESULT EAUTH", r.stdout)

    def test_harness_storage_kat_torn_commit_is_ok(self):
        r = self._run_harness_mode("storage-kat", b"torn-commit")
        self.assertEqual(r.rc, 0, r.stderr)
        self.assertIn("RESULT OK", r.stdout)

    def test_harness_storage_kat_spool_cap_is_enospace(self):
        r = self._run_harness_mode("storage-kat", b"spool-cap-rejection")
        self.assertEqual(r.rc, 0, r.stderr)
        self.assertIn("RESULT ENOSPACE", r.stdout)

    def test_harness_storage_kat_nonce_reuse_is_eauth(self):
        r = self._run_harness_mode("storage-kat", b"secure-nonce-reuse")
        self.assertEqual(r.rc, 0, r.stderr)
        self.assertIn("RESULT EAUTH", r.stdout)

    def test_harness_storage_kat_powerfail_seal_zero_fault_address(self):
        r = self._run_harness_mode("storage-kat", b"powerfail-seal-cfsr")
        self.assertEqual(r.rc, 0, r.stderr)
        self.assertIn("RESULT OK", r.stdout)

    def test_harness_transport_kat_reentrant_send_is_ebusy(self):
        r = self._run_harness_mode("transport-kat", b"reentrant-send")
        self.assertEqual(r.rc, 0, r.stderr)
        self.assertIn("RESULT EBUSY", r.stdout)

    def test_harness_transport_kat_duplicate_fragment_is_ok(self):
        r = self._run_harness_mode("transport-kat", b"duplicate-fragment")
        self.assertEqual(r.rc, 0, r.stderr)
        self.assertIn("RESULT OK", r.stdout)

    def test_harness_transport_kat_conflicting_fragment_is_ecorrupt(self):
        r = self._run_harness_mode("transport-kat", b"conflicting-fragment")
        self.assertEqual(r.rc, 0, r.stderr)
        self.assertIn("RESULT ECORRUPT", r.stdout)

    def test_harness_rejects_null_workspace_on_encrypted_envelope(self):
        path = find_harness(os.environ.get("LATCH_REDTEAM_HARNESS"))
        if path is None:
            self.skipTest("harness not built")
        with tempfile.TemporaryDirectory() as directory:
            input_path = os.path.join(directory, "encrypted.bin")
            with open(input_path, "wb") as stream:
                stream.write(encrypted_envelope())
            r = run_cmd([path, "lep-null", input_path], timeout_s=10)
        self.assertEqual(r.rc, 0, r.stderr)
        self.assertIn("RESULT EINVAL", r.stdout)

    def test_harness_unknown_subcommand_is_usage_error(self):
        path = find_harness(os.environ.get("LATCH_REDTEAM_HARNESS"))
        if path is None:
            self.skipTest("harness not built")
        r = run_cmd([path, "not-a-mode", "does-not-exist.bin"], timeout_s=10)
        self.assertEqual(r.rc, 2)
        self.assertIn("unknown subcommand", r.stderr)
        self.assertNotIn("RESULT", r.stdout)

    def test_harness_prints_result_token(self):
        # The harness is optional in this test environment; when present it must
        # print a RESULT line and exit 0 for a valid subcommand.
        path = os.environ.get("LATCH_REDTEAM_HARNESS")
        if not path or not os.path.exists(path):
            self.skipTest("harness not built")
        with tempfile.NamedTemporaryFile() as f:
            f.write(b"not-a-lep-envelope")
            f.flush()
            r = run_cmd([path, "lep", f.name], timeout_s=10)
        self.assertEqual(r.rc, 0)
        self.assertRegex(r.stdout, r"RESULT [A-Z]+")


class BoardTest(unittest.TestCase):
    def test_board_non_tty_emits_no_cursor_codes(self):
        stream = io.StringIO()  # isatty() -> False
        ui = UI(stream=stream)
        with ui.board(2, ["lep", "crypto"]) as board:
            board.start(0); board.update(0, "case 1/13"); board.finish(0, "PASS", "ok")
        self.assertNotIn("\x1b[", stream.getvalue())

    def test_row_ui_routes_results_and_swallows_chrome(self):
        stream = io.StringIO()
        ui = UI(stream=stream, force_render=True)
        with ui.board(1, ["lep"]) as board:
            row = RowUI(board, 0, ui)
            row.header("noise"); row.finish([])
            row.ok("bad magic: PASS")
            board.finish(0, "PASS", "bad magic: PASS")
        text = stream.getvalue()
        self.assertNotIn("noise", text)
        self.assertIn("bad magic: PASS", text)

    def test_header_echoes_latch_card(self):
        stream = io.StringIO()
        ui = UI(stream=stream, force_render=True)
        ui.header("red-team simulations")
        text = stream.getvalue()
        for token in ("LAST STATE / LATCH", "Latch", "Crash evidence that survives reboot",
                      "C11 / LEP v1 / Apache-2.0", "FAULT", "RETAIN", "REBOOT", "SPOOL", "SEND"):
            self.assertIn(token, text)
        self.assertNotIn("╭", text)

    def test_header_is_bounded_and_suppressed_when_requested(self):
        stream = io.StringIO()
        UI(stream=stream, force_render=True).header("red-team simulations")
        self.assertLessEqual(len(stream.getvalue().splitlines()), 8)
        for kwargs in ({"quiet": True}, {"json": True}):
            suppressed = io.StringIO()
            UI(stream=suppressed, **kwargs).header("red-team simulations")
            self.assertEqual(suppressed.getvalue(), "")
        plain = io.StringIO()
        with mock.patch.dict(os.environ, {"NO_COLOR": "1"}):
            UI(stream=plain).header("red-team simulations")
        self.assertNotIn("\x1b[", plain.getvalue())
        self.assertIn("Crash evidence that survives reboot", plain.getvalue())

    def test_interactive_board_appends_permanent_final_marks(self):
        stream = io.StringIO()
        with mock.patch.dict(os.environ, {"CI": "", "NO_COLOR": ""}):
            ui = UI(stream=stream, force_render=True)
            with ui.board(13, ["lep", "crypto"]) as board:
                board.start(0)
                board.update(0, "case 3/13")
                board.finish(0, "PASS", "case 3/13: ok")
                board.finish(1, "FAIL", "case 3/13: no")
        text = stream.getvalue()
        self.assertIn("\r", text)
        self.assertNotIn("\x1b[2A", text)
        self.assertNotIn("\x1b[2K", text)
        self.assertIn("◆", text)
        self.assertIn("✗", text)
        self.assertIn("3/13", text)

    def test_row_ui_handles_delegate_detail_updates(self):
        stream = io.StringIO()
        ui = UI(stream=stream)
        with ui.board(2, ["lep"]) as board:
            row = RowUI(board, 0, ui)
            self.assertFalse(row.json)
            with row.spinner("scanning") as handle:
                handle.update("scanning: 1/2")
            with row.progress(2, "cases") as handle:
                handle.update()
        self.assertIn("cases · 1/2", stream.getvalue())

    def test_row_progress_numeric_update_sets_counter(self):
        stream = io.StringIO()
        with mock.patch.dict(os.environ, {"CI": "", "NO_COLOR": ""}):
            ui = UI(stream=stream, force_render=True)
            with ui.board(13, ["lep"]) as board:
                handle = RowUI(board, 0, ui).progress(13, "cases")
                handle.update(5)
        text = stream.getvalue()
        self.assertIn("5/13", text)
        self.assertNotIn("0/13", text)

    def test_realistic_stage_results_show_true_count_without_fabricated_total(self):
        stream = io.StringIO()
        ui = UI(stream=stream)
        with ui.board(7, ["lep"]) as board:
            row = RowUI(board, 0, ui)
            row.ok("lep/null-workspace-encrypted: PASS")
            row.fail("lep/truncation: FAIL")
            row.skip("lep/version", "harness unavailable")
        text = stream.getvalue()
        self.assertIn("lep/version", text)  # last result line wins the detail field
        self.assertIn("3 done", text)
        self.assertIn("ETA --", text)
        self.assertNotIn("0/7", text)
        self.assertNotIn("7/7", text)

    def test_expected_stage_total_drives_live_counter_and_eta(self):
        stream = io.StringIO()
        ui = UI(stream=stream)
        with ui.board(7, ["lep"]) as board:
            board.set_expected(0, 13)
            row = RowUI(board, 0, ui)
            row.ok("lep/null-workspace-encrypted: PASS")
            row.ok("lep/valid-envelope: PASS")
            row.ok("lep/truncation: PASS")
            board._rows[0]["started"] -= 1.0  # deterministic one second of throughput
        text = stream.getvalue()
        self.assertIn("3/13", text)
        self.assertNotIn("0/13", text)
        self.assertIn("ETA ", text)
        self.assertNotIn("ETA --", text)

    def test_incidental_fraction_is_not_mistaken_for_a_case_counter(self):
        stream = io.StringIO()
        ui = UI(stream=stream)
        with ui.board(1, ["lep"]) as board:
            RowUI(board, 0, ui).ok("3/4 of samples were inspected")
        text = stream.getvalue()
        self.assertIn("1 done", text)
        self.assertIn("ETA --", text)
        self.assertNotIn("ETA 0", text)

    def test_live_status_stays_within_terminal_width(self):
        stream = io.StringIO()
        with mock.patch.dict(os.environ, {"CI": "", "NO_COLOR": ""}):
            ui = UI(stream=stream, force_render=True)
            with ui.board(2, ["short", "long"]) as board:
                board.update(0, "x")
                board.update(1, "y" * 60)
                board.finish(0, "PASS", "ok")
                board.finish(1, "PASS", "fine")
        text = stream.getvalue()
        self.assertNotIn("\x1b[1A", text)
        self.assertNotIn("\x1b[2K", text)
        visible = [_ANSI_RE.sub("", line) for line in text.splitlines()]
        live = [line for line in visible if "workers" in line]
        self.assertTrue(live)
        self.assertLessEqual(max(len(line) for line in live), 99)

    def test_unexpected_finish_status_uses_neutral_mark(self):
        stream = io.StringIO()
        ui = UI(stream=stream)
        with ui.board(1, ["lep"]) as board:
            board.finish(0, "UNKNOWN", "odd status")
        text = stream.getvalue()
        self.assertIn("?", text)
        self.assertNotIn("◆", text)

    def test_bool_progress_update_is_not_treated_as_a_number(self):
        stream = io.StringIO()
        ui = UI(stream=stream)
        with ui.board(2, ["lep"]) as board:
            RowUI(board, 0, ui).progress(2, "cases").update(True)
        text = stream.getvalue()
        self.assertIn("True", text)
        self.assertNotIn("1/2", text)

    def test_negative_posix_sysconf_is_unknown_memory(self):
        from . import ui as ui_module

        for values in ((-1, 4096), (100, -1)):
            with mock.patch.object(ui_module.os, "name", "posix"), \
                 mock.patch.object(ui_module.os, "sysconf", side_effect=values, create=True):
                self.assertIsNone(ui_module.available_memory_bytes())

    def test_ui_ok_writes_to_injected_stream(self):
        stream = io.StringIO()
        captured = io.StringIO()
        with contextlib.redirect_stdout(captured):
            UI(stream=stream).ok("done")
        self.assertIn("done", stream.getvalue())
        self.assertEqual(captured.getvalue(), "")


class OrchestratorTest(unittest.TestCase):
    def test_parallel_results_keep_stage_order(self):
        from .run_all import run_stages

        stages = [("s" + str(index), fake_stage(index, delay=(0.3 if index == 0 else 0.0)))
                  for index in range(3)]
        results = run_stages(UI(stream=io.StringIO(), json=True), stages, workers=3)
        self.assertEqual([r.name for r in results], ["s0", "s1", "s2"])

    def test_stage_exception_is_recorded_as_fail(self):
        from .run_all import run_stages

        def boom(ui, harness, timeout_s):
            raise RuntimeError("stage exploded")

        results = run_stages(UI(stream=io.StringIO(), json=True),
                             [("boom", boom)], workers=1)
        self.assertEqual(summary(results)["fail"], 1)
        self.assertIn("stage exploded", results[0].detail)

    def test_json_stdout_is_single_object_with_parallel_stages(self):
        from . import run_all

        calls = []

        def pass_run(*args, **kwargs):
            calls.append(1)
            return [Result("probe", "PASS", "")]

        def fake_write(results, *, build_dir, harness):
            return {
                "results": [item.to_dict() for item in results],
                "summary": summary(results),
                "not_hardware_tested": True,
            }

        modules = (run_all.check_project, run_all.sim_lep, run_all.sim_crypto,
                   run_all.sim_replay, run_all.sim_storage, run_all.sim_transport,
                   run_all.sim_faults)
        patches = [mock.patch.object(module, "run", side_effect=pass_run) for module in modules]
        patches += [
            mock.patch.object(run_all, "_prepare",
                              return_value=(None, "build/redteam", "harness unavailable: test")),
            mock.patch.object(run_all, "_write_reports", side_effect=fake_write),
        ]
        out = io.StringIO()
        with contextlib.ExitStack() as stack:
            for patch in patches:
                stack.enter_context(patch)
            with contextlib.redirect_stdout(out):
                code = run_all.main(["--json"])
        payload = json.loads(out.getvalue())  # stdout is exactly one JSON object
        self.assertEqual(code, 0)
        self.assertEqual(payload["summary"]["fail"], 0)
        self.assertEqual(len(calls), 7)
        self.assertTrue(payload["not_hardware_tested"])

    def test_workers_flag_controls_pool_size(self):
        from . import run_all

        seen = []

        def fake_run_stages(ui, stages, workers, **kwargs):
            seen.append(workers)
            return [Result("probe", "PASS", "")]

        with mock.patch.object(run_all, "_prepare", return_value=(None, "build/redteam", "")), \
             mock.patch.object(run_all, "run_stages", side_effect=fake_run_stages), \
             mock.patch.object(run_all, "_write_reports", side_effect=lambda results, **kw: {
                 "results": [], "summary": summary(results), "not_hardware_tested": True,
             }), contextlib.redirect_stdout(io.StringIO()):
            code = run_all.main(["--json", "--workers", "1"])
        self.assertEqual(code, 0)
        self.assertEqual(seen, [1])

    def test_main_uses_adaptive_workers_when_no_flag_is_given(self):
        from . import run_all

        seen = []

        def fake_run_stages(ui, stages, workers, **kwargs):
            seen.append(workers)
            return [Result("probe", "PASS", "")]

        fake_write = lambda results, **kw: {
            "results": [], "summary": summary(results), "not_hardware_tested": True,
        }
        with mock.patch.object(run_all, "adaptive_workers", return_value=4) as adaptive, \
             mock.patch.object(run_all, "_prepare", return_value=(None, "build/redteam", "")), \
             mock.patch.object(run_all, "run_stages", side_effect=fake_run_stages), \
             mock.patch.object(run_all, "_write_reports", side_effect=fake_write), \
             mock.patch.dict(os.environ, {"NO_COLOR": "1", "CI": ""}), \
             contextlib.redirect_stdout(io.StringIO()):
            code = run_all.main([])
        adaptive.assert_called_once_with()
        self.assertEqual(seen, [4])
        self.assertEqual(code, 0)

    def test_quiet_suppresses_verbose_table(self):
        from . import run_all

        modules = (run_all.check_project, run_all.sim_lep, run_all.sim_crypto,
                   run_all.sim_replay, run_all.sim_storage, run_all.sim_transport,
                   run_all.sim_faults)
        patches = [mock.patch.object(module, "run", side_effect=lambda *a, **k: [
            Result("probe", "PASS", "")]) for module in modules]
        patches += [
            mock.patch.object(run_all, "_prepare", return_value=(None, "build/redteam", "")),
            mock.patch.object(run_all, "_write_reports", side_effect=lambda results, **kw: {
                "results": [], "summary": summary(results), "not_hardware_tested": True,
            }),
        ]
        out = io.StringIO()
        with contextlib.ExitStack() as stack:
            for patch in patches:
                stack.enter_context(patch)
            with contextlib.redirect_stdout(out):
                code = run_all.main(["--quiet", "--verbose"])
        text = out.getvalue()
        self.assertEqual(code, 0)
        self.assertIn("RESULT:", text)
        self.assertNotIn("elapsed_ms", text)

    def test_run_stages_sets_expected_cases_from_mapping(self):
        from .run_all import run_stages

        def stage(ui, harness, timeout_s):
            ui.ok("lep/null-workspace-encrypted: PASS")
            ui.ok("lep/truncation: PASS")
            return [Result("a", "PASS", ""), Result("b", "PASS", "")]

        stream = io.StringIO()
        results = run_stages(UI(stream=stream), [("lep", stage)], workers=1,
                             expected={"lep": 2})
        text = stream.getvalue()
        self.assertEqual(len(results), 2)
        self.assertIn("2/2", text)
        self.assertNotIn("0/1", text)

    def test_expected_stage_total_is_derived_from_module_scenarios(self):
        from . import run_all
        from .sim_lep import _scenarios

        self.assertEqual(run_all._expected_stage_total(run_all.sim_lep), len(_scenarios()))
        self.assertGreater(run_all._expected_stage_total(run_all.sim_lep), 0)
        self.assertIsNone(run_all._expected_stage_total(run_all.check_project))

    def test_verbose_table_lists_each_result_with_timing(self):
        from .run_all import _print_verbose_table

        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            _print_verbose_table([Result("probe", "PASS", "ok", 12)])
        text = out.getvalue()
        for token in ("scenario", "status", "elapsed_ms", "probe", "PASS", "ok", "12"):
            self.assertIn(token, text)

    def test_report_payload_has_global_not_hardware_tested(self):
        from .run_all import _with_disclaimer

        payload = _with_disclaimer({
            "results": [Result("lep", "SKIP", "harness not built").to_dict()],
            "summary": {"pass": 0, "fail": 0, "skip": 1},
        })
        self.assertTrue(payload["not_hardware_tested"])
        self.assertEqual(payload["summary"]["skip"], 1)
        self.assertEqual(payload["summary"]["pass"], 0)

    def test_build_dir_is_derived_from_harness_location(self):
        from .run_all import _build_dir_from_harness

        with tempfile.TemporaryDirectory() as directory:
            tree = pathlib.Path(directory) / "build" / "redteam"
            harness_dir = tree / "Debug"
            harness_dir.mkdir(parents=True)
            harness = harness_dir / "redteam-harness.exe"
            harness.write_bytes(b"")
            (tree / "CMakeCache.txt").write_text("", encoding="utf-8")
            self.assertEqual(pathlib.Path(_build_dir_from_harness(str(harness))), tree.resolve())

    def test_harness_outside_build_tree_is_not_assumed(self):
        from .run_all import _NO_TREE, _build_dir_from_harness

        with tempfile.TemporaryDirectory() as directory:
            harness = pathlib.Path(directory) / "redteam-harness"
            harness.write_bytes(b"")
            self.assertEqual(_build_dir_from_harness(str(harness)), _NO_TREE)

    def test_payload_records_derived_build_dir_and_harness(self):
        from .run_all import _with_disclaimer

        payload = _with_disclaimer({}, build_dir="build/redteam", harness="/tmp/redteam-harness")
        self.assertEqual(payload["build_dir"], "build/redteam")
        self.assertEqual(payload["harness"], "/tmp/redteam-harness")

    def test_explicit_missing_harness_is_a_fail_usage_error(self):
        from . import run_all

        with tempfile.TemporaryDirectory() as directory:
            missing = os.path.join(directory, "redteam-harness-does-not-exist")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                code = run_all.main(["--json", "--harness", missing])
            self.assertNotEqual(code, 0)
            payload = json.loads(out.getvalue())  # stdout remains one JSON object
            self.assertEqual(payload["summary"]["fail"], 1)
            self.assertTrue(payload["not_hardware_tested"])

    def test_prepare_only_uses_build_redteam(self):
        from . import run_all

        calls: list[list[str]] = []

        def fake_run_cmd(argv, **kwargs):
            calls.append(list(argv))
            return CommandResult(1, "", "forced configure failure", False)

        with mock.patch.object(run_all, "find_harness", return_value=None), \
             mock.patch.object(run_all, "run_cmd", side_effect=fake_run_cmd), \
             mock.patch.object(run_all.shutil, "which", return_value="/usr/bin/cmake"):
            harness, build_dir, reason = run_all._prepare(None, 1.0)
        self.assertIsNone(harness)
        self.assertEqual(build_dir, "build/redteam")
        self.assertIn("forced configure failure", reason)
        self.assertTrue(calls)
        for argv in calls:
            self.assertNotIn("--preset", argv)
            self.assertNotIn("host-debug", argv)

    def test_build_search_ignores_host_debug(self):
        from . import check_project

        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            (root / "build" / "host-debug").mkdir(parents=True)
            (root / "build" / "host-debug" / "CTestTestfile.cmake").write_text("", encoding="utf-8")
            with mock.patch.object(check_project, "_ROOT", root):
                self.assertIsNone(check_project._find_build_dir())
                (root / "build" / "redteam").mkdir(parents=True)
                (root / "build" / "redteam" / "CTestTestfile.cmake").write_text("", encoding="utf-8")
                self.assertEqual(check_project._find_build_dir(), "build/redteam")


class HygieneScanTest(unittest.TestCase):
    def test_hygiene_allowlists_pinned_sha_and_kat(self):
        files = [".github/workflows/osv.yml", "tests/test_crypto_vectors.c"]
        results = hygiene_scan(files)
        self.assertTrue(all(r.status == "PASS" for r in results))

    def test_hygiene_flags_real_credential_pattern(self):
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "leak.txt")
            with open(path, "w", encoding="utf-8") as stream:
                # Assembled at runtime so the credential shape is not itself
                # committed to this test-only source file.
                stream.write('api_key = "' + "AKIA" + "A1B2C3D4E5F6G7H8" + '"\n')
            results = hygiene_scan([path])
        self.assertEqual(len(results), 1)
        self.assertEqual(results[0].status, "FAIL")

    def test_hygiene_allows_only_pinned_sha_in_workflows(self):
        # test-only pinned action SHA used as a KAT-style allowlist probe
        sha = "3d3c42e5aac5ba805825da76410c181273ba90b1"
        pinned = f"      - uses: actions/checkout@{sha} # v7\n"
        self.assertEqual(_scan_text(".github/workflows/example.yml", pinned), [])
        unpinned = f"      token: {sha}\n"
        findings = _scan_text(".github/workflows/example.yml", unpinned)
        self.assertTrue(any(f.kind == "hex" for f in findings))

    def test_hygiene_flags_unlabelled_bare_hex_in_test_file(self):
        raw_key = "0123456789abcdef" * 4  # built at runtime; 64-hex raw-key shape
        text = f'static const char key[] = "{raw_key}";\n'
        findings = _scan_text("tests/test_example.c", text)
        self.assertTrue(any(f.kind == "hex" for f in findings))

    def test_hygiene_allows_labelled_kat_hex_in_test_file(self):
        raw_key = "0123456789abcdef" * 4
        text = f"// known-answer test key\nstatic const char key[] = \"{raw_key}\";\n"
        self.assertEqual(_scan_text("tests/test_example.c", text), [])

    def test_hygiene_marks_binary_as_skipped_not_passed(self):
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "blob.bin")
            with open(path, "wb") as stream:
                stream.write(b"a\x00b")
            results = hygiene_scan([path])
        self.assertEqual(len(results), 1)
        self.assertEqual(results[0].status, "SKIP")
        self.assertIn("binary", results[0].detail)

    def test_hygiene_summary_is_one_result_with_scanned_and_skipped_counts(self):
        with tempfile.TemporaryDirectory() as directory:
            text = os.path.join(directory, "ok.txt")
            binary = os.path.join(directory, "blob.bin")
            with open(text, "w", encoding="utf-8") as stream:
                stream.write("plain text\n")
            with open(binary, "wb") as stream:
                stream.write(b"a\x00b")
            result = hygiene_result(hygiene_scan([text, binary]), 7)
        self.assertEqual(result.name, "hygiene")
        self.assertEqual(result.status, "PASS")
        self.assertIn("scanned=1", result.detail)
        self.assertIn("skipped=1", result.detail)
        self.assertEqual(result.elapsed_ms, 7)

    def test_hygiene_summary_fails_when_a_file_has_findings(self):
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "leak.txt")
            with open(path, "w", encoding="utf-8") as stream:
                stream.write('api_key = "' + "AKIA" + "A1B2C3D4E5F6G7H8" + '"\n')
            result = hygiene_result(hygiene_scan([path]))
        self.assertEqual(result.status, "FAIL")
        self.assertIn("scanned=1", result.detail)
        self.assertIn("findings=1", result.detail)


class FaultSimulationTest(unittest.TestCase):
    def test_fault_report_declares_not_hardware_tested(self):
        from .sim_faults import render_fault_report

        md = render_fault_report([Result("cortex-m", "PASS", "")])
        self.assertIn("not hardware-tested", md)

    def test_fault_report_disclaimer_has_no_mojibake(self):
        from .sim_faults import DISCLAIMER, render_fault_report

        md = render_fault_report([Result("rv64", "PASS", "")])
        self.assertIn("not hardware-tested", md)
        self.assertIn(DISCLAIMER, md)
        # U+00D4 U+00C7 U+00F6 ("\u00d4\u00c7\u00f6") is a Mac-Roman
        # mis-decoding of an em dash; U+FFFD is a replacement character.
        for marker in ("\u00d4\u00c7\u00f6", "\ufffd"):
            self.assertNotIn(marker, DISCLAIMER)
            self.assertNotIn(marker, md)


class DocumentationTest(unittest.TestCase):
    def test_docs_state_host_model_not_hardware(self):
        root = pathlib.Path(__file__).resolve().parents[2]
        text = (root / "docs" / "redteam-simulations.md").read_text(encoding="utf-8")
        self.assertIn("not hardware-tested", text)
        self.assertIn("run_all.py", text)
        self.assertIn("Regression dependencies", text)

    def test_docs_explain_parallel_workers_and_metaphor(self):
        root = pathlib.Path(__file__).resolve().parents[2]
        docs_path = root / "docs" / "redteam-simulations.md"
        text = docs_path.read_text(encoding="utf-8")
        self.assertIn("not AI subagents", text)
        self.assertIn("--verbose", text)
        self.assertIn("parallel", text)

    def test_ci_allows_cold_build_timeouts(self):
        root = pathlib.Path(__file__).resolve().parents[2]
        workflow = (root / ".github" / "workflows" / "redteam.yml").read_text(encoding="utf-8")
        self.assertEqual(workflow.count("--timeout 300"), 2)


class ContractDriftTest(unittest.TestCase):
    def test_host_flags_tlv_and_event_cap_match_public_headers(self):
        root = pathlib.Path(__file__).resolve().parents[2]
        envelope = (root / "include/laststate/envelope.h").read_text(encoding="utf-8")
        config = (root / "include/laststate/config.h").read_text(encoding="utf-8")
        flags = dict(re.findall(r"^#define\s+LS_ENVELOPE_(\w+)\s+(\d+)u", envelope, re.M))
        self.assertEqual(int(flags["AUTHENTICATED"]), FLAG_AUTHENTICATED)
        self.assertEqual(int(flags["ENCRYPTED"]), FLAG_ENCRYPTED)
        self.assertEqual(int(flags["AEAD"]), FLAG_AEAD)
        self.assertEqual(int(flags["TRUNCATED"]), FLAG_TRUNCATED)
        self.assertEqual(
            KNOWN_FLAGS,
            sum(int(flags[name]) for name in
                ("AUTHENTICATED", "ENCRYPTED", "AEAD", "TRUNCATED")),
        )
        assigned = [int(value) for value in
                    re.findall(r"LS_TLV_\w+\s*=\s*(\d+)", envelope)]
        self.assertEqual(MAX_ASSIGNED_TLV, max(assigned))
        event_cap = re.search(r"^#define\s+LS_MAX_EVENT_SIZE\s+(\d+)u", config, re.M)
        self.assertIsNotNone(event_cap)
        self.assertEqual(MAX_EVENT_SIZE, int(event_cap.group(1)))


class _TTY(io.StringIO):
    def isatty(self):
        return True


class BoardRenderTest(unittest.TestCase):
    def test_stream_board_leaves_no_stale_text(self):
        stream = _TTY()
        with mock.patch.dict(os.environ, {"CI": "", "NO_COLOR": ""}):
            ui = UI(stream=stream, force_render=True)
            with ui.board(1, ["lep"]) as board:
                board.result(0, "x" * 120)
                board.result(0, "short")
                board.finish(0, "PASS", "short")
        text = stream.getvalue()
        self.assertNotIn("\x1b[1A", text)
        self.assertNotIn("\x1b[2K", text)
        self.assertNotIn("x" * 20, text)
        self.assertIn("short", text)

    def test_board_redraws_while_stage_is_silent(self):
        stream = _TTY()
        with mock.patch.dict(os.environ, {"CI": "", "NO_COLOR": ""}):
            ui = UI(stream=stream, force_render=True)
            with ui.board(1, ["check"]) as board:
                board.start(0)
                time.sleep(0.30)
        self.assertGreater(stream.getvalue().count("\r"), 2)

    def test_detail_is_clipped_to_terminal_width(self):
        with mock.patch.dict(os.environ, {"CI": "", "NO_COLOR": ""}), \
             mock.patch("tools.redteam.ui.shutil.get_terminal_size",
                        return_value=os.terminal_size((60, 24))):
            stream = _TTY()
            ui = UI(stream=stream, force_render=True)
            with ui.board(1, ["lep"]) as board:
                board.result(0, "z" * 200)
        visible = _ANSI_RE.sub("", stream.getvalue()).splitlines()
        self.assertTrue(visible)
        self.assertLessEqual(max(len(line) for line in visible), 59)

    def test_interrupt_does_not_wait_for_pool_shutdown(self):
        from .run_all import run_stages

        with mock.patch("tools.redteam.run_all.as_completed",
                        side_effect=KeyboardInterrupt):
            with self.assertRaises(KeyboardInterrupt):
                run_stages(UI(stream=io.StringIO(), json=True),
                           [("lep", fake_stage(0, 0))], workers=1)


if __name__ == "__main__":
    unittest.main()
