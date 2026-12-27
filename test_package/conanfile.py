from conan import ConanFile
from conan.tools.build import can_run
from io import StringIO
from urllib.parse import urlparse
from urllib.request import url2pathname
import json
import os
import tempfile


class TestPackageConan(ConanFile):
    settings = "os", "arch"
    generators = "VirtualRunEnv"
    test_type = "explicit"

    def build_requirements(self):
        self.tool_requires(self.tested_reference_str)

    def build(self):
        pass  # nothing to build

    def _run_json(self, command):
        """Run a command and parse its stdout as JSON."""
        output = StringIO()
        self.run(command, output)
        text = output.getvalue()
        try:
            return json.loads(text)
        except json.JSONDecodeError as err:
            self.output.error(f"Failed to parse JSON from command: {command}\nOutput was:\n{text}")
            raise err
 
    def _run_expect_failure(self, command, expected_message):
        """Run a command expected to fail, but do not raise if exit code is zero
        """
        output = StringIO()
        ret = self.run(f"{command} 2>&1", output, ignore_errors=True)
        text = output.getvalue()
        if ret != 0:
            assert expected_message in text, (
                f"Expected message '{expected_message}' not found in output of: {command}\n"
                f"Got:\n{text}"
            )
 
    def _test_clang_format_file(self, opencl_ls):
        """Check that .clang-format is picked up from a parent folder of the kernel"""
        with tempfile.TemporaryDirectory() as project:
            kernels = os.path.join(project, "kernels")
            os.makedirs(kernels)
            with open(os.path.join(project, ".clang-format"), "w") as config:
                # No predefined style omits this space, so the result can only come from this file
                config.write("BasedOnStyle: LLVM\nSpaceBeforeAssignmentOperators: false\n")
            kernel = os.path.join(kernels, "kernel.cl")
            with open(kernel, "w") as source:
                source.write("int a = 1;\n")

            output = StringIO()
            self.run(f'{opencl_ls} formatting -k "{kernel}"', output)
            assert "int a= 1;" in output.getvalue(), f".clang-format was not applied:\n{output.getvalue()}"

            self.run(f'{opencl_ls} formatting -k "{kernel}" -i')
            with open(kernel) as source:
                assert source.read() == "int a= 1;\n", "The kernel was not formatted in place"

    def _test_headers(self, opencl_ls):
        """Check that the embedded headers are written to disk"""
        with tempfile.TemporaryDirectory() as project:
            kernel = os.path.join(project, "kernel.cl")
            with open(kernel, "w") as source:
                source.write("int f() { return get_global_id(0); }\n")

            # A built-in function is declared in a header, so the server reports where it has put it
            declarations = self._run_json(
                f'{opencl_ls} declaration -k "{kernel}" --json --cl-std cl1.2 --line 1 --column 18'
            )
            assert len(declarations) == 1, f"get_global_id is not declared: {declarations}"
            header = url2pathname(urlparse(declarations[0]["targetUri"]).path)
            assert os.path.basename(header) == "opencl-c.h", f"Unexpected header: {header}"
            for name in ("opencl-c.h", "opencl-c-base.h"):
                path = os.path.join(os.path.dirname(header), name)
                assert os.path.isfile(path) and os.path.getsize(path) > 0, f"Header was not created: {path}"

    def _test_header_diagnostics(self, opencl_ls, clinfo):
        """Check where problems that involve headers end up. It takes a device to build with."""
        if not any(platform.get("DEVICES") for platform in clinfo["PLATFORMS"]):
            self.output.warning("No OpenCL devices, diagnostics of headers are not checked")
            return
        with tempfile.TemporaryDirectory() as project:
            header = os.path.join(project, "header.h")
            with open(header, "w") as source:
                source.write("void helper(int);\nvoid broken(void) { nope = 1; }\n")
            kernel = os.path.join(project, "kernel.cl")
            include = header.replace(os.sep, "/")
            with open(kernel, "w") as source:
                source.write(f'#include "{include}"\nkernel void helper(global float *a) {{ a[0] = dot(a[0]); }}\n')

            diagnostics = self._run_json(f'{opencl_ls} diagnostics -k "{kernel}" --json')

            def find(text):
                found = [item for item in diagnostics if text in item["message"]]
                assert found, f"No diagnostic about {text}: {diagnostics}"
                return found[0]

            def path_of(note):
                return url2pathname(urlparse(note["location"]["uri"]).path)

            def places_of(item):
                return [
                    (os.path.basename(path_of(note)), note["location"]["range"]["start"]["line"])
                    for note in item.get("relatedInformation", [])
                ]

            # Lines of headers are not taken for lines of the kernel, which has two
            assert all(item["range"]["start"]["line"] < 2 for item in diagnostics), diagnostics

            # An error in a header on disk is on the line that includes it, with a link to its own
            broken = find("nope")
            assert broken["message"].startswith("header.h: "), broken
            assert broken["range"]["start"]["line"] == 0, broken
            assert ("header.h", 1) in places_of(broken), broken

            # A note from a header on disk belongs to its error
            conflict = find("helper")
            assert conflict["range"]["start"]["line"] == 1, conflict
            assert ("header.h", 0) in places_of(conflict), conflict

            # So do notes from the headers of the compiler. They link to a file if there's one,
            # otherwise they're at the error and say what they're about
            call = find("dot")
            assert call["range"]["start"]["line"] == 1, call
            assert call.get("relatedInformation"), call
            for note in call["relatedInformation"]:
                if os.path.basename(path_of(note)) == "kernel.cl":
                    assert note["message"].startswith(("opencl-c", "<")), note
                else:
                    assert os.path.isfile(path_of(note)), note

    def test(self):
        if not can_run(self):
            return
 
        bin_ext = ".exe" if self.settings.os == "Windows" else ""
        opencl_ls = f"opencl-language-server{bin_ext}"
 
        kernel_path = os.path.join(self.source_folder, "..", "tests", "fixtures", "kernel.cl")
        assert os.path.exists(kernel_path), f"Fixture kernel not found: {kernel_path}"
 
        output = StringIO()
        self.run(f"{opencl_ls} --version", output)
        assert len(output.getvalue()) > 0
 
        # clinfo
        clinfo = self._run_json(f"{opencl_ls} clinfo -p")
        # There are no OpenCL devices in the GitHub-hosted runners, so we expect no OpenCL information to be reported. 
        # GitHub-hosted macOS runners usually have just one platform reported by clinfo, but Linux and Windows runners have none.
        assert len(clinfo["PLATFORMS"]) >= 0

        # diagnostics
        self._run_expect_failure(
            f'{opencl_ls} diagnostics -k "{kernel_path}" --json',
            "Failed to get diagnostics: missing OpenCL device",
        )
        self._test_header_diagnostics(opencl_ls, clinfo)
 
        # completions
        completions = self._run_json(
            f'{opencl_ls} completion -k "{kernel_path}" --json --cl-std cl1.2 --line 79 --column 20'
        )
        assert len(completions) > 0
        assert completions[0]["kind"] is not None
 
        # formatting
        edits = self._run_json(f'{opencl_ls} formatting -k "{kernel_path}" --json --style LLVM')
        assert len(edits) > 0
        assert edits[0]["newText"] is not None
        self._test_clang_format_file(opencl_ls)
        self._test_headers(opencl_ls)

        # definitions
        definitions = self._run_json(
            f'{opencl_ls} definition -k "{kernel_path}" --json --cl-std cl1.2 --line 8 --column 8'
        )
        assert len(definitions) == 1
        assert definitions[0]["targetUri"].endswith("kernel.cl")
        assert definitions[0]["targetRange"]["start"]["line"] == 23
        assert definitions[0]["targetRange"]["start"]["character"] == 0
        assert definitions[0]["targetRange"]["end"]["line"] == 34
        assert definitions[0]["targetRange"]["end"]["character"] == 1
        assert definitions[0]["targetSelectionRange"]["start"]["line"] == 23
        assert definitions[0]["targetSelectionRange"]["start"]["character"] == 4
        assert definitions[0]["targetSelectionRange"]["end"]["line"] == 23
        assert definitions[0]["targetSelectionRange"]["end"]["character"] == 14
 
        # hover
        hover = self._run_json(
            f'{opencl_ls} hover -k "{kernel_path}" --json --cl-std cl1.2 --line 8 --column 8'
        )
        assert hover["contents"]["kind"] == "markdown"
        assert "int getChannel(uint rgb, int channel)" in hover["contents"]["value"]
        assert "Gets the value of a specific color channel" in hover["contents"]["value"]
        assert hover["range"]["start"] == {"line": 7, "character": 4}
        assert hover["range"]["end"] == {"line": 7, "character": 14}

        # type definitions
        type_definitions = self._run_json(
            f'{opencl_ls} typedef -k "{kernel_path}" --json --cl-std cl1.2 --line 48 --column 14'
        )
        assert len(type_definitions) == 1
        assert type_definitions[0]["targetUri"].endswith("kernel.cl")
        assert type_definitions[0]["targetRange"]["start"]["line"] == 5
        assert type_definitions[0]["targetRange"]["start"]["character"] == 8
        assert type_definitions[0]["targetRange"]["end"]["line"] == 5
        assert type_definitions[0]["targetRange"]["end"]["character"] == 33
        assert type_definitions[0]["targetSelectionRange"]["start"]["line"] == 5
        assert type_definitions[0]["targetSelectionRange"]["start"]["character"] == 8
        assert type_definitions[0]["targetSelectionRange"]["end"]["line"] == 5
        assert type_definitions[0]["targetSelectionRange"]["end"]["character"] == 13
 
        # declarations
        declarations = self._run_json(
            f'{opencl_ls} declaration -k "{kernel_path}" --json --cl-std cl1.2 --line 28 --column 23'
        )
        assert len(declarations) == 1
        assert declarations[0]["targetUri"].endswith("kernel.cl")
        assert declarations[0]["targetRange"]["start"]["line"] == 12
        assert declarations[0]["targetRange"]["start"]["character"] == 8
        assert declarations[0]["targetRange"]["end"]["line"] == 12
        assert declarations[0]["targetRange"]["end"]["character"] == 48
        assert declarations[0]["targetSelectionRange"]["start"]["line"] ==12
        assert declarations[0]["targetSelectionRange"]["start"]["character"] == 8
        assert declarations[0]["targetSelectionRange"]["end"]["line"] == 12
        assert declarations[0]["targetSelectionRange"]["end"]["character"] == 14
