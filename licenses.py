# Conan deployer that gathers licenses into the output_folder.
# Execute "conan install . --output-folder=.conan-install --deployer=licenses --build=missing"
# or use "./build.py conan-install"

from conan.tools.files import load, copy, download, save
from pathlib import Path
import logging

llvm_version = "20.1.0"
llvm_license_url = f"https://raw.githubusercontent.com/llvm/llvm-project/llvmorg-{llvm_version}/clang/LICENSE.TXT"

# The server has text of the OpenCL C specification, its notice is the same for every patch release
spec_version = "3.0.19"
spec_notice_url = f"https://raw.githubusercontent.com/KhronosGroup/OpenCL-Docs/v{spec_version}/copyrights-ccby.txt"
spec_license_url = "https://creativecommons.org/licenses/by/4.0/legalcode.txt"
# CC BY asks to say that the material was changed
spec_changes = (
    "The OpenCL language server includes prototypes and descriptions of the built-in\n"
    "functions of the OpenCL C specification, converted to plain text.\n"
)

def deploy(graph, output_folder, **kwargs):
    licenses_dir = Path(output_folder) / "licenses"
    for _, dep in graph.root.conanfile.dependencies.items():
        src = Path(dep.package_folder) / "licenses"
        dst = licenses_dir / str(dep)
        dst.mkdir(exist_ok=True, parents=True)
        logging.info(f"Copy '{src}/*' to '{dst}'")
        copy(graph.root.conanfile, "*", src, dst)

    root_dir = Path(graph.root.path).parent
    version = load(graph.root.conanfile, root_dir / "version").strip()
    ocls_output = licenses_dir / "opencl-language-server" / version
    ocls_output.mkdir(exist_ok=True, parents=True)
    logging.info(f"Copy '{root_dir}/LICENSE' to '{ocls_output}'")
    copy(graph.root.conanfile, "LICENSE", root_dir, ocls_output)

    llvm_output = licenses_dir / "llvm" / llvm_version
    llvm_output.mkdir(exist_ok=True, parents=True)
    download(graph.root.conanfile, llvm_license_url, llvm_output / "LICENSE.TXT")

    spec_output = licenses_dir / "opencl-specification" / spec_version
    spec_output.mkdir(exist_ok=True, parents=True)
    download(graph.root.conanfile, spec_notice_url, spec_output / "NOTICE.txt")
    download(graph.root.conanfile, spec_license_url, spec_output / "LICENSE.txt")
    save(graph.root.conanfile, spec_output / "CHANGES.txt", spec_changes)
