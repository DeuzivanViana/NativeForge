#!/usr/bin/env python3
"""Tests nf_exec.c on Linux: glibc's loader stands in for Android's linker64, which runs a
program given as its argument in the same way. Usage: test_nf_exec.py (needs cc)."""
import errno
import os
import platform
import shutil
import subprocess
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.join(HERE, "../../main/cpp/nf_exec.c")
LOADER = {"x86_64": "/lib64/ld-linux-x86-64.so.2", "aarch64": "/lib/ld-linux-aarch64.so.1"}[platform.machine()]


class NfExecTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = os.path.realpath(tempfile.mkdtemp(prefix="nf-exec-"))
        cls.bin = os.path.join(cls.root, "bin")
        os.mkdir(cls.bin)
        cls.library = os.path.join(cls.root, "libnativeforge_exec.so")
        subprocess.run([
            "cc", "-shared", "-fPIC", "-O2", "-Wall", "-Wextra", "-Werror", "-fvisibility=hidden", "-fno-builtin",
            "-U_FORTIFY_SOURCE", "-fno-delete-null-pointer-checks", "-Wno-nonnull-compare", f'-DNF_LINKER64="{LOADER}"', f'-DNF_LINKER32="{LOADER}"', '-DNF_LINKER_NAME="ld-linux"',
            '-DNF_SHELL="/bin/sh"', '-DNF_DEFAULT_PATH="/bin"', f'-DNF_IS_APP_FILE(p)=starts_with(p, "{cls.root}/")',
            SOURCE, "-o", cls.library, "-ldl"], check=True)
        cls.probe = os.path.join(cls.bin, "probe")
        subprocess.run(["cc", "-pie", "-fPIE", os.path.join(HERE, "probe.c"), "-o", cls.probe], check=True)
        cls.bionic = os.path.join(cls.root, "libbionic.so")
        subprocess.run(["cc", "-shared", "-fPIC", "-U_FORTIFY_SOURCE", os.path.join(HERE, "bionic.c"), "-o", cls.bionic], check=True)
        cls.link = os.path.join(cls.bin, "probe++")
        os.symlink("probe", cls.link)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.root)

    def script(self, name, text, mode=0o755):
        path = os.path.join(self.bin, name)
        with open(path, "w") as f:
            f.write(text)
        os.chmod(path, mode)
        return path

    def run_program(self, *args, how=None, cwd=None, preload=None, **env):
        """Starts args[0] as LinkerExec does. [how] is what probe calls to start the program after it."""
        full = {"PATH": f"{self.bin}:/bin:/usr/bin", "LD_PRELOAD": preload or self.library, "NF_SELF_EXE": self.probe, **env}
        if how:
            full["HOW"] = how
        done = subprocess.run([LOADER, *args], env=full, cwd=cwd or self.root, text=True,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=20)
        return dict(line.split("=", 1) for line in done.stdout.splitlines() if "=" in line), done

    def assert_linked(self, out, program, argv0=None):
        self.assertEqual(os.path.realpath(LOADER), out["kernel"])  # the kernel ran the loader
        for call in ("readlink", "readlinkat", "realpath"):
            self.assertEqual(program, out[call])                   # the program sees itself
        self.assertEqual(argv0 or program, out["arg0"])

    def test_every_call_starts_the_program_through_the_linker(self):
        for how in ("execv", "execve", "execvp", "execvpe", "execl", "execlp", "execle", "vfork", "spawn", "spawnp"):
            with self.subTest(how):
                out, done = self.run_program(self.probe, self.probe, "one", "two words", how=how)
                self.assert_linked(out, self.probe)
                self.assertEqual(["one", "two words"], [out["arg1"], out["arg2"]], done.stdout)
                self.assertIn(self.library, out["preload"])

    def test_a_libc_that_calls_its_own_public_functions(self):
        # Android's readlink() calls readlinkat(), and its posix_spawn() calls execve(): both come back here.
        both = f"{self.library}:{self.bionic}"
        for how in ("execv", "vfork", "spawn", "spawnp"):
            with self.subTest(how):
                out, done = self.run_program(self.probe, self.link, "one", how=how, preload=both)
                self.assertEqual(0, done.returncode, done.stdout)
                self.assert_linked(out, self.probe, argv0=self.link)
                self.assertEqual("one", out["arg1"])

    def test_a_program_that_names_the_linker_itself(self):
        out, _ = self.run_program(self.link, LOADER, self.probe, "one", how="execv", NF_SELF_EXE="/stale")
        self.assertEqual([self.probe, "one"], [out["arg0"], out["arg1"]])
        self.assertEqual(self.probe, out["readlink"])

    def test_names_are_found_on_path(self):
        for how in ("execvp", "execlp", "spawnp", "vfork"):
            with self.subTest(how):
                out, _ = self.run_program(self.probe, "probe", "one", how=how)
                self.assert_linked(out, self.probe)

    def test_a_replaced_environment_keeps_the_library_and_gains_the_program(self):
        out, _ = self.run_program(self.probe, self.probe, how="execve")
        self.assertEqual("envp", out["mark"])
        self.assertEqual(self.library, out["preload"])

    def test_other_preloads_stay_and_the_library_is_not_repeated(self):
        libm = subprocess.run(["cc", "-print-file-name=libm.so.6"], capture_output=True, text=True).stdout.strip()
        both = f"{self.library}:{libm}"
        out, _ = self.run_program(self.probe, self.probe, how="execv", preload=both)
        self.assertEqual(both, out["preload"])

    def test_a_symlink_keeps_its_name_but_resolves_as_the_program(self):
        # clang++ is a link to clang: argv[0] selects the driver, /proc/self/exe finds its folder.
        out, _ = self.run_program(self.probe, self.link, how="execv")
        self.assert_linked(out, self.probe, argv0=self.link)

    def test_relative_paths(self):
        out, _ = self.run_program(self.probe, "bin/probe", how="execv")
        self.assert_linked(out, self.probe, argv0=os.path.join(self.root, "bin/probe"))

    def test_system_programs_run_directly(self):
        copy = "/bin/readlink"
        _, done = self.run_program(self.probe, copy, "/proc/self/exe", how="execv")
        self.assertEqual(os.path.realpath(copy), done.stdout.strip())

    def test_scripts_run_with_their_interpreter(self):
        system = self.script("system-script", "#!/bin/sh\necho \"$0|$1|$2\"\n")
        _, done = self.run_program(self.probe, system, "a", "b c", how="execv")
        self.assertEqual(f"{system}|a|b c", done.stdout.strip())

        own = self.script("own-script", f"#! {self.probe}  -x  flag \nbody\n")
        out, _ = self.run_program(self.probe, own, "a", how="execv")
        self.assert_linked(out, self.probe)
        self.assertEqual(["-x  flag", own, "a"], [out["arg1"], out["arg2"], out["arg3"]])

        nested = self.script("nested-script", f"#!{own}\n")
        out, _ = self.run_program(self.probe, nested, "a", how="execv")
        self.assertEqual(["-x  flag", own, nested, "a"], [out[f"arg{i}"] for i in range(1, 5)])

    def test_programs_started_by_the_system_shell(self):
        script = self.script("wrapper", f"#!/bin/sh\nexec {self.probe} \"$@\"\n")
        out, _ = self.run_program(self.probe, script, "a", how="execv")
        self.assert_linked(out, self.probe)
        out, _ = self.run_program(self.probe, f"{self.probe} a && true", how="system")
        self.assertEqual("a", out["arg1"])

    def test_a_script_without_an_interpreter_line_runs_with_the_shell_from_execvp_only(self):
        plain = self.script("plain", "echo plain $1\n")
        _, done = self.run_program(self.probe, "plain", "x", how="execvp")
        self.assertEqual("plain x", done.stdout.strip())
        out, _ = self.run_program(self.probe, plain, how="execv")
        self.assertEqual(str(errno.ENOEXEC), out["errno"])

    def test_errors_are_the_ones_execve_gives(self):
        denied = self.script("denied", "#!/bin/sh\necho ran\n", mode=0o644)
        missing_interpreter = self.script("orphan", f"#!{self.root}/none\n")
        loop = os.path.join(self.bin, "loop")
        self.script("loop", f"#!{loop}\n")
        for path, how, expected in (
            (denied, "execv", errno.EACCES), (denied, "spawn", errno.EACCES), ("denied", "execvp", errno.EACCES),
            (os.path.join(self.root, "none"), "execv", errno.ENOENT), ("no-such-program", "execvp", errno.ENOENT),
            ("no-such-program", "spawnp", errno.ENOENT), (missing_interpreter, "execv", errno.ENOENT),
            (self.bin, "execv", errno.EACCES), (loop, "execv", errno.ELOOP), ("", "execvp", errno.ENOENT),
        ):
            with self.subTest(path=path, how=how):
                out, _ = self.run_program(self.probe, path, how=how)
                self.assertEqual(str(expected), out.get("errno"))

    def test_an_overlong_interpreter_line_is_refused_not_cut(self):
        path = self.script("long", "#!" + self.probe + " " + "x" * 5000 + "\n")
        out, _ = self.run_program(self.probe, path, how="execv")
        self.assertEqual(str(errno.ENOEXEC), out["errno"])

    def test_real_tools_build_and_run_a_program(self):
        """make, ninja, cmake and python from the system start the app's programs through the library."""
        project = os.path.join(self.root, "project")
        os.mkdir(project)
        with open(os.path.join(project, "Makefile"), "w") as f:
            f.write(f"all:\n\t@{self.probe} from-make\n")
        with open(os.path.join(project, "build.ninja"), "w") as f:
            f.write(f"rule run\n  command = {self.probe} from-ninja > $out\nbuild out.txt: run\n")
        env = {"PATH": f"{self.bin}:/bin:/usr/bin", "LD_PRELOAD": self.library}
        for command, name in ((["make"], "from-make"), (["ninja"], "from-ninja"),
                              (["python3", "-c", f"import subprocess; subprocess.run(['{self.probe}', 'from-python'])"], "from-python"),
                              (["cmake", "-E", "env", self.probe, "from-cmake"], "from-cmake")):
            tool = shutil.which(command[0])  # may live outside [env]'s PATH, as on GitHub's runners
            if tool is None:
                continue
            with self.subTest(command[0]):
                done = subprocess.run([tool, *command[1:]], cwd=project, env=env, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
                text = done.stdout
                if command[0] == "ninja":
                    with open(os.path.join(project, "out.txt")) as f:
                        text = f.read()
                out = dict(line.split("=", 1) for line in text.splitlines() if "=" in line)
                self.assertEqual(name, out.get("arg1"), text)
                self.assert_linked(out, self.probe)


if __name__ == "__main__":
    unittest.main()
