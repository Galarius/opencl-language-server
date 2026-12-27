# Conan deployer that gathers licenses into the output_folder.
# Execute "conan install . --output-folder=.conan-install --deployer=licenses --build=missing"
# or use "./build.py conan-install"
#
# THIRD_PARTY_LICENSES.txt in the output folder is released together with the binary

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
    "functions of the OpenCL C specification, converted to Markdown.\n"
)


def collect_notices(conanfile, title, folder):
    # Only the files at the top: folders inside also license what is not in the binary
    files = sorted(path for path in folder.iterdir() if path.is_file())
    texts = [load(conanfile, path).strip() for path in files]
    return "\n\n".join([f"{'=' * 80}\n{title}\n{'=' * 80}", *texts])

def deploy(graph, output_folder, **kwargs):
    licenses_dir = Path(output_folder) / "licenses"
    # The licenses of what the binary is made of
    released = []
    for require, dep in graph.root.conanfile.dependencies.items():
        src = Path(dep.package_folder) / "licenses"
        dst = licenses_dir / str(dep)
        dst.mkdir(exist_ok=True, parents=True)
        logging.info(f"Copy '{src}/*' to '{dst}'")
        copy(graph.root.conanfile, "*", src, dst)
        if not (require.build or require.test):
            released.append((str(dep), dst))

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

    components = [
        (f"opencl-language-server {version}", ocls_output),
        (f"LLVM/Clang {llvm_version}", llvm_output),
        (f"OpenCL C specification {spec_version}", spec_output),
        *sorted(released),
    ]
    notices = [collect_notices(graph.root.conanfile, *component) for component in components]
    save(graph.root.conanfile, Path(output_folder) / "THIRD_PARTY_LICENSES.txt", "\n\n".join(notices) + "\n")
