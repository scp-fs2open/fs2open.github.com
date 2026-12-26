"""Tests for run_batch.py. They need no FreeSpace Open install: a stub "engine" (a Python script run by the
current interpreter) stands in for the executable and writes the -sim_result sidecar the real engine writes.

    python -m unittest tools/headless_batch/test_run_batch.py
"""

import functools
import json
import os
import stat
import sys
import tempfile
import unittest
from unittest.mock import patch
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run_batch  # noqa: E402

STUB_OK = r"""
import json, os, sys
args = sys.argv[1:]
def arg(flag):
    return args[args.index(flag) + 1]
json.dump({"schema": 1, "mission": arg("-start_mission").upper(), "seed": int(arg("-seed")),
           "fixed_dt": float(arg("-fixed_dt")), "max_sim_time": float(arg("-max_sim_time")),
           "simulated_seconds": 12.5, "wall_seconds": 0.5, "time_limit_reached": True,
           "termination": "time_limit", "goals": [], "keep_stdout": os.environ.get("FSO_KEEP_STDOUT")},
          open(arg("-sim_result"), "w"))
"""
STUB_START_FAILED = STUB_OK.replace('"time_limit"', '"start_failed"')
STUB_PLAYER_DIED = STUB_OK.replace('"time_limit"', '"player_died"').replace("True", "False")
STUB_SLEEP = "import time; time.sleep(60)"
STUB_CRASH = "import sys; sys.exit(3)"
# What the engine prints to stderr under -noninteractive for a warning, then a Lua error (message, separator, traceback)
LUA_ERROR_STDERR = ('WARNING: "a warning" at ship.cpp:10\n\n'
                    'LUA ERROR: [string "hbtest-sct.tbm - On Frame"]:22: \'end\' expected near \'<eof>\'\n\n'
                    + "-" * 66 + "\nstack traceback:\n\t[C]: ?\n" + "-" * 66 + "\n")
ERROR_STDERR = 'WARNING: "a warning" at ship.cpp:10\n\nError: Mission sm9-99 not found\nFile: missionparse.cpp\nLine: 42\n\n'
STUB_LUA_ERROR = f"import sys; sys.stderr.write({LUA_ERROR_STDERR!r}); sys.exit(1)"


class Fixture(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.base = self.root / "base"
        (self.base / "data" / "players").mkdir(parents=True)
        (self.base / "root_fs2.vp").write_bytes(b"vp")
        (self.base / "data" / "players" / "Tester.json").write_text("{}")
        (self.base / "data" / "debug.log").write_text("noise")
        (self.base / "mymod" / "data").mkdir(parents=True)
        (self.base / "mymod" / "data" / "mod.vp").write_bytes(b"vp")
        (self.base / "mymod" / "data" / "table.tbm").write_text("x")
        self.engine = Path(sys.executable)

    def tearDown(self):
        self._tmp.cleanup()

    def plan_file(self, **overrides):
        plan = {"engine": str(self.engine), "base_workspace": str(self.base), "output_dir": str(self.root / "out"),
                "mission": "test-mission", "pilot": "Tester", "max_sim_time": 20, "mods": ["mymod"],
                "seed_start": 500, "repeats": 3, "workers": 2, "base_port": 40000}
        plan.update(overrides)
        path = self.root / "plan.json"
        path.write_text(json.dumps(plan))
        return path

    def stub(self, source):
        path = self.root / "stub.py"
        path.write_text(source)
        return (str(path),)


class PlanTests(Fixture):
    def test_defaults_and_seed_expansion(self):
        plan = run_batch.load_plan(self.plan_file())
        self.assertEqual(plan["seeds"], [500, 501, 502])
        self.assertAlmostEqual(plan["fixed_dt"], 1 / 30)
        self.assertEqual(plan["workers"], 2)

    def test_explicit_seeds_win_over_seed_start(self):
        self.assertEqual(run_batch.load_plan(self.plan_file(seeds=[7, 9]))["seeds"], [7, 9])

    def test_rejects_bad_plans_with_a_message_that_names_the_problem(self):
        cases = {
            "unknown plan keys": {"fixd_dt": 0.1},
            "fixed_dt must be at least": {"fixed_dt": 0},
            "fixed_dt must be at least 1.52587890625e-05 and at most 0.25": {"fixed_dt": 0.5},
            "max_sim_time": {"max_sim_time": -1},
            "max_sim_time must be at least 1.52587890625e-05 and at most 32767.0": {"max_sim_time": 40000},
            "max_sim_time must be at least": {"max_sim_time": 1 / 131072},
            "seeds must be": {"seeds": [0]},
            "simple name": {"mission": "../escape"},
            "mod directory not found": {"mods": ["nope"]},
            "no stored pilot": {"pilot": "Ghost"},
            "port range": {"base_port": 65000, "repeats": 1000},
            "engine must be a path string": {"engine": 5},
            "base_workspace must be a path string": {"base_workspace": ["x"]},
            "output_dir must be a path string": {"output_dir": "a\0b"},
        }
        for fragment, overrides in cases.items():
            with self.subTest(fragment):
                with self.assertRaises(run_batch.PlanError) as ctx:
                    run_batch.load_plan(self.plan_file(**overrides))
                self.assertIn(fragment, str(ctx.exception))

    def test_missing_required_keys_are_listed(self):
        path = self.root / "plan.json"
        path.write_text(json.dumps({"engine": str(self.engine)}))
        with self.assertRaises(run_batch.PlanError) as ctx:
            run_batch.load_plan(path)
        self.assertIn("base_workspace", str(ctx.exception))
        self.assertIn("pilot", str(ctx.exception))

    def test_reserved_flags_are_rejected_even_with_the_engine_flag_check_disabled(self):
        for values in (["-SEED", "999"], ["-MOD", "mymod"], ["-SIM_RESULT", "elsewhere.json"], ["--help"]):
            with self.subTest(values=values):
                path = self.plan_file(extra_args=values)
                with self.assertRaisesRegex(run_batch.PlanError, "runner-owned"):
                    run_batch.load_plan(path)
                self.assertEqual(run_batch.main([str(path), "--dry-run", "--skip-flag-check"]), 2)

    def test_fingerprint_changes_for_same_path_same_size_engine_replacement(self):
        candidate = self.root / "engine"
        candidate.write_bytes(b"12")
        plan = run_batch.load_plan(self.plan_file(engine=str(candidate)))
        before = run_batch.plan_fingerprint(plan)
        candidate.write_bytes(b"13")
        self.assertNotEqual(run_batch.plan_fingerprint(plan), before)

    def test_base_workspace_without_vp_files_is_rejected(self):
        (self.base / "root_fs2.vp").unlink()
        with self.assertRaises(run_batch.PlanError):
            run_batch.load_plan(self.plan_file())

    def test_output_dir_on_another_volume_is_rejected(self):
        original = run_batch._volume_of
        try:
            run_batch._volume_of = lambda path: 1 if path == Path(os.path.abspath(self.base)) else 2
            with self.assertRaises(run_batch.PlanError) as ctx:
                run_batch.load_plan(self.plan_file())
            self.assertIn("same volume", str(ctx.exception))
        finally:
            run_batch._volume_of = original

    @unittest.skipUnless(sys.platform == "win32", "the path limit is a Windows limit")
    def test_a_too_long_output_dir_is_rejected_with_the_allowed_length(self):
        with self.assertRaises(run_batch.PlanError) as ctx:
            run_batch.check_path_length(self.base, ["mymod"], self.root / "out", limit=60)
        self.assertIn("too long", str(ctx.exception))
        self.assertIn("at most", str(ctx.exception))
        run_batch.check_path_length(self.base, ["mymod"], self.root / "out", limit=10000)  # roomy limit: no error


class RunTests(Fixture):
    def test_command_has_the_headless_flags_and_the_per_run_values(self):
        plan = run_batch.load_plan(self.plan_file(extra_args=["-nosound"]))
        command = run_batch.build_command(plan, 501, 40001, Path("r.json"))
        self.assertEqual(command[0], str(self.engine))
        for flag in ("-headless", "-noninteractive", "-portable_mode", "-nomovies", "-nosound"):
            self.assertIn(flag, command)
        self.assertEqual(command[command.index("-seed") + 1], "501")
        self.assertEqual(command[command.index("-port") + 1], "40001")
        self.assertEqual(command[command.index("-start_mission") + 1], "test-mission.fs2")
        self.assertEqual(command[command.index("-mod") + 1], "mymod")
        self.assertEqual(command[command.index("-max_sim_time") + 1], "20.0")

    def test_workspace_hardlinks_packs_copies_the_rest_and_skips_logs(self):
        destination = self.root / "w"
        run_batch.prepare_workspace(self.base, destination, ["mymod"])
        self.assertEqual((destination / "root_fs2.vp").stat().st_ino, (self.base / "root_fs2.vp").stat().st_ino)
        self.assertEqual((destination / "mymod" / "data" / "mod.vp").stat().st_ino,
                         (self.base / "mymod" / "data" / "mod.vp").stat().st_ino)
        (destination / "mymod" / "data" / "table.tbm").write_text("changed")
        self.assertEqual((self.base / "mymod" / "data" / "table.tbm").read_text(), "x")  # a run cannot write through
        self.assertFalse((destination / "data" / "debug.log").exists())
        self.assertTrue((destination / "data" / "players" / "Tester.json").is_file())

    def test_relative_symlink_pack_stages_and_hashes_the_target_bytes(self):
        target = self.root / "actual-pack.vp"
        target.write_bytes(b"one")
        link = self.base / "linked.vp"
        try:
            link.symlink_to(Path("..") / target.name)
        except OSError as exc:
            if sys.platform == "win32" and exc.winerror == 1314:
                self.skipTest("Windows does not grant permission to create symlinks")
            raise
        plan = run_batch.load_plan(self.plan_file())
        original_fingerprint = run_batch.plan_fingerprint(plan)
        destination = self.root / "w"
        run_batch.prepare_workspace(self.base, destination, ["mymod"])
        staged = destination / link.name
        self.assertFalse(staged.is_symlink())
        self.assertTrue(staged.samefile(target))
        self.assertEqual(staged.read_bytes(), b"one")
        target.write_bytes(b"two")
        self.assertEqual(staged.read_bytes(), b"two")
        self.assertNotEqual(run_batch.plan_fingerprint(plan), original_fingerprint)

    def test_dotted_mission_keeps_its_identity_through_the_engine(self):
        missions = self.base / "data" / "missions"
        missions.mkdir()
        (missions / "trial.fs2").write_text("ordinary goal")
        (missions / "trial.v2.fs2").write_text("dotted goal")
        stub = STUB_OK.replace(
            'json.dump(', 'from pathlib import Path\n'
            'loaded = Path(arg("-start_mission")).stem + ".fs2"\n'
            'goal = (Path("data/missions") / loaded).read_text()\njson.dump('
        ).replace('"goals": []', '"goals": [{"name": goal, "type": "primary", "status": "complete"}]')
        launcher = self.stub(stub)
        for index, (mission, goal) in enumerate((("trial.v2", "dotted goal"), ("trial", "ordinary goal"),
                                                 ("trial.v2.FS2", "dotted goal"))):
            with self.subTest(mission=mission):
                plan = run_batch.load_plan(self.plan_file(mission=mission))
                record = run_batch.run_one(plan, index, 500, launcher=launcher)
                self.assertEqual(record["status"], "ok", record["problems"])
                self.assertEqual(record["sim_result"]["goals"][0]["name"], goal)
        plan = run_batch.load_plan(self.plan_file(mission="trial.v2"))
        wrong_result = stub.replace('arg("-start_mission").upper()', '"trial.fs2"')
        record = run_batch.run_one(plan, 3, 500, launcher=self.stub(wrong_result))
        self.assertEqual(record["status"], "failed")
        self.assertIn("does not match requested mission", " ".join(record["problems"]))

    def base_files_writable(self):
        return {name: os.access(self.base / name, os.W_OK)
                for name in ("root_fs2.vp", "mymod/data/mod.vp", "data/players/Tester.json")}

    def test_removing_a_workspace_keeps_the_mode_of_read_only_base_packs(self):
        for name in ("root_fs2.vp", "mymod/data/mod.vp"):
            os.chmod(self.base / name, stat.S_IREAD)
        try:
            workspace = self.root / "w"
            run_batch.prepare_workspace(self.base, workspace, ["mymod"])
            run_batch.remove_workspace(workspace, self.base)
            self.assertFalse(workspace.exists())
            self.assertEqual(self.base_files_writable(),
                             {"root_fs2.vp": False, "mymod/data/mod.vp": False, "data/players/Tester.json": True})
        finally:
            for name in ("root_fs2.vp", "mymod/data/mod.vp"):
                os.chmod(self.base / name, stat.S_IREAD | stat.S_IWRITE)

    @unittest.skipUnless(sys.platform == "win32", "only Windows refuses to delete an open file")
    def test_a_file_that_cannot_be_deleted_leaves_the_base_workspace_unchanged(self):
        workspace = self.root / "w"
        run_batch.prepare_workspace(self.base, workspace, ["mymod"])
        for held in ("data/players/Tester.json", "root_fs2.vp"):  # a copied file and a hardlinked pack
            with self.subTest(held):
                with open(workspace / held, "rb"):
                    with self.assertRaises(PermissionError):
                        run_batch.remove_workspace(workspace, self.base)
                self.assertEqual(set(self.base_files_writable().values()), {True})

    def test_the_cleanup_handler_raises_other_failures_unchanged(self):
        workspace = self.root / "w"
        run_batch.prepare_workspace(self.base, workspace, ["mymod"])
        path = str(workspace / "data" / "players" / "Tester.json")
        error = PermissionError("in use")
        for given in (error, (PermissionError, error, None)):  # onexc passes the exception, onerror sys.exc_info()
            with self.subTest(type(given).__name__):
                with self.assertRaises(PermissionError) as ctx:
                    run_batch._retry_writable(workspace, self.base, os.unlink, path, given)
                self.assertIs(ctx.exception, error)
                self.assertTrue(os.path.exists(path))
        self.assertEqual(set(self.base_files_writable().values()), {True})

    def test_successful_run_collects_the_sidecar(self):
        plan = run_batch.load_plan(self.plan_file())
        record = run_batch.run_one(plan, 1, 501, launcher=self.stub(STUB_OK))
        self.assertEqual(record["status"], "ok", record["problems"])
        self.assertEqual(record["sim_result"]["seed"], 501)
        # without it the Windows engine sends its output to the runner's console instead of stdout.txt/stderr.txt
        self.assertEqual(record["sim_result"]["keep_stdout"], "1")
        self.assertEqual(record["port"], 40001)
        self.assertTrue((plan["output_dir"] / "runs" / "r0001" / "result.json").is_file())

    def test_the_engines_own_error_text_is_reported(self):
        self.assertEqual(run_batch.engine_reason(ERROR_STDERR), "Error: Mission sm9-99 not found")
        self.assertTrue((run_batch.engine_reason(LUA_ERROR_STDERR) or "").startswith("LUA ERROR: [string"))
        self.assertIsNone(run_batch.engine_reason('WARNING: "only a warning" at a.cpp:1\n'))
        plan = run_batch.load_plan(self.plan_file())
        record = run_batch.run_one(plan, 0, 500, launcher=self.stub(STUB_LUA_ERROR))
        self.assertEqual(record["status"], "failed")
        self.assertTrue(any(p.startswith("engine said: LUA ERROR") for p in record["problems"]), record["problems"])

    def test_crash_and_missing_sidecar_are_failures_not_silent(self):
        plan = run_batch.load_plan(self.plan_file())
        record = run_batch.run_one(plan, 0, 500, launcher=self.stub(STUB_CRASH))
        self.assertEqual(record["status"], "failed")
        self.assertEqual(record["exit_code"], 3)
        self.assertTrue(any("no -sim_result" in p for p in record["problems"]))

    def test_relative_output_dir_still_finds_the_engine_result(self):
        # The engine runs in its run folder, so a relative -sim_result path would be written there instead.
        old_cwd = os.getcwd()
        os.chdir(self.root)
        try:
            plan = run_batch.load_plan(self.plan_file(output_dir="out"))
            record = run_batch.run_one(plan, 0, 500, launcher=self.stub(STUB_OK))
        finally:
            os.chdir(old_cwd)
        self.assertEqual(record["status"], "ok", record["problems"])

    def test_a_mission_that_never_started_is_a_failure(self):
        plan = run_batch.load_plan(self.plan_file())
        record = run_batch.run_one(plan, 0, 500, launcher=self.stub(STUB_START_FAILED))
        self.assertEqual(record["status"], "failed")
        self.assertTrue(any("start_failed" in p for p in record["problems"]))

    def test_a_player_death_is_an_outcome_not_a_failure(self):
        plan = run_batch.load_plan(self.plan_file())
        record = run_batch.run_one(plan, 0, 500, launcher=self.stub(STUB_PLAYER_DIED))
        self.assertEqual(record["status"], "ok", record["problems"])

    def test_resume_reruns_interrupted_unreadable_and_reseeded_runs_and_keeps_good_ones(self):
        path = self.plan_file(seeds=[7, 8, 9, 10], repeats=None, seed_start=None)
        runs = self.root / "out" / "runs"
        (runs / "r0000" / "w").mkdir(parents=True)  # interrupted before it wrote result.json
        (runs / "r0001").mkdir()
        (runs / "r0001" / "result.json").write_text('{"status": "ok", "se')  # interrupted mid-write
        (runs / "r0002").mkdir()
        (runs / "r0002" / "result.json").write_text(json.dumps({"index": 2, "seed": 99, "status": "ok"}))  # old plan
        (runs / "r0003").mkdir()
        kept = {"index": 3, "seed": 10, "status": "ok", "exit_code": 0, "timed_out": False,
                "sim_result": {"schema": 1, "mission": "test-mission", "seed": 10, "fixed_dt": 1 / 30,
                               "max_sim_time": 20, "simulated_seconds": 1.0, "wall_seconds": .5,
                               "time_limit_reached": True, "termination": "time_limit", "goals": []}, "problems": [],
                "plan_fingerprint": run_batch.plan_fingerprint(run_batch.load_plan(path))}
        (runs / "r0003" / "result.json").write_text(json.dumps(kept))
        original = run_batch.run_one
        run_batch.run_one = functools.partial(original, launcher=self.stub(STUB_OK))
        try:
            self.assertEqual(run_batch.main([str(path), "--resume", "--skip-flag-check"]), 0)
        finally:
            run_batch.run_one = original
        for index, seed in enumerate([7, 8, 9]):
            record = json.loads((runs / f"r{index:04d}" / "result.json").read_text())
            self.assertEqual((record["status"], record["seed"]), ("ok", seed))
        self.assertEqual(json.loads((runs / "r0003" / "result.json").read_text()), kept)  # not rerun

    def test_engine_result_must_match_the_plan_and_be_valid_json(self):
        cases = (
            ("effective seed", 'int(arg("-seed"))', "999", "does not match requested seed"),
            ("mission", 'arg("-start_mission").upper()', '"other"', "does not match requested mission"),
            ("schema", '"schema": 1', '"schema": True', "expected engine result schema"),
            ("boolean duration", '"wall_seconds": 0.5', '"wall_seconds": False', "wall_seconds"),
            ("bad timestep", 'float(arg("-fixed_dt"))', '0.2', "does not match requested"),
            ("nonfinite", '12.5', 'float("nan")', "non-finite JSON number"),
            ("negative", '12.5', '-1', "simulated_seconds"),
            ("bad goal", '"goals": []', '"goals": [{"name":"x","type":"primary","status":"wrong"}]', "goals"),
        )
        plan = run_batch.load_plan(self.plan_file())
        for index, (name, needle, replacement, error) in enumerate(cases):
            with self.subTest(name=name):
                record = run_batch.run_one(plan, index, 500, launcher=self.stub(STUB_OK.replace(needle, replacement, 1)))
                self.assertEqual(record["status"], "failed")
                self.assertTrue(any(error in p for p in record["problems"]), record["problems"])

    def test_resume_reruns_changed_input_and_wrong_engine_identity(self):
        path = self.plan_file(seeds=[77, 78], repeats=None, seed_start=None, extra_args=["-nosound"])
        runs = self.root / "out" / "runs"
        argv = [str(path), "--resume", "--skip-flag-check"]
        original = run_batch.run_one
        run_batch.run_one = functools.partial(original, launcher=self.stub(STUB_OK))
        try:
            def verify(expected):
                self.assertEqual(run_batch.main(argv), 0)
                summary = json.loads((self.root / "out" / "summary.json").read_text())
                self.assertEqual(summary["kept_from_previous"], expected)

            verify(0)
            verify(2)
            (self.base / "data" / "debug.log").write_text("new noise")
            verify(2)
            (self.base / "mymod" / "data" / "table.tbm").write_text("y")
            verify(0)
            record_path = runs / "r0000" / "result.json"
            record = json.loads(record_path.read_text())
            record["sim_result"]["seed"] = 999
            record_path.write_text(json.dumps(record))
            verify(1)
            self.assertEqual(json.loads(record_path.read_text())["sim_result"]["seed"], 77)
        finally:
            run_batch.run_one = original

    def test_resume_keeps_finished_runs_when_base_port_changes(self):
        overrides = {"seeds": [77, 78], "repeats": None, "seed_start": None}
        path = self.plan_file(**overrides)
        runs = self.root / "out" / "runs"
        launcher = self.stub(STUB_OK)
        with patch.object(run_batch, "run_one", functools.partial(run_batch.run_one, launcher=launcher)):
            self.assertEqual(run_batch.main([str(path), "--skip-flag-check"]), 0)
            (runs / "r0001" / "result.json").unlink()
            self.plan_file(base_port=41000, **overrides)
            self.assertEqual(run_batch.main([str(path), "--resume", "--skip-flag-check"]), 0)
            summary = json.loads((self.root / "out" / "summary.json").read_text())
            self.assertEqual(summary["kept_from_previous"], 1)
            for index, port in enumerate((40000, 41001)):
                record = json.loads((runs / f"r{index:04d}" / "result.json").read_text())
                self.assertEqual(record["port"], port)

    def test_timeout_kills_the_process(self):
        plan = run_batch.load_plan(self.plan_file(timeout_seconds=1))
        record = run_batch.run_one(plan, 0, 500, launcher=self.stub(STUB_SLEEP))
        self.assertTrue(record["timed_out"])
        self.assertEqual(record["status"], "failed")
        self.assertLess(record["wall_seconds"], 30)

    def test_summary_counts_and_rate(self):
        ok = {"status": "ok", "exit_code": 0, "timed_out": False, "sim_result": {"simulated_seconds": 10.0, "termination": "time_limit"}}
        bad = {"status": "failed", "exit_code": 3, "timed_out": False, "sim_result": None}
        summary = run_batch.summarize([ok, ok, bad], batch_wall=5.0)
        self.assertEqual((summary["runs"], summary["ok"], summary["failed"]), (3, 2, 1))
        self.assertEqual(summary["simulated_seconds_per_wall_second"], 4.0)
        self.assertEqual(summary["terminations"], {"time_limit": 2})


if __name__ == "__main__":
    unittest.main()
