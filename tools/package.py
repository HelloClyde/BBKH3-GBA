"""Assemble the verified application and corresponding sources in a clean clone."""
import hashlib
import io
from pathlib import Path
import subprocess
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/artifacts"


def git(repo, *args):
    return subprocess.check_output(["git", "-C", ROOT / repo, *args])


def archive(name, entries):
    target = OUT / name
    with ZipFile(target, "w") as z:
        for path, data in sorted(entries.items()):
            z.writestr(ZipInfo(path), data, ZIP_DEFLATED)
    with ZipFile(target) as z:
        if z.testzip() or set(z.namelist()) != set(entries):
            raise ValueError(name)
    return target


def main():
    sources = {}
    versions = []
    for repo in (".", "third_party/gpsp", "third_party/gnuboy", "vendor/h3-sdk"):
        revision = git(repo, "rev-parse", "HEAD").decode().strip()
        if git(repo, "status", "--porcelain", "--untracked-files=no"):
            raise ValueError(f"Modified checkout: {repo}")
        if repo != "." and git(".", "rev-parse", "HEAD:" + repo).decode().strip() != revision:
            raise ValueError(f"Unexpected dependency revision: {repo}")
        versions.append(f"{revision}  {repo}\n")
        with ZipFile(io.BytesIO(git(repo, "archive", "--format=zip", "HEAD"))) as z:
            for path in z.namelist():
                if not path.endswith("/"):
                    sources[(Path(repo) / path).as_posix()] = z.read(path)
    sources["SOURCE-REVISIONS.txt"] = "".join(versions).encode("ascii")
    package = (ROOT / "dist/GameBoy.bua").read_bytes()
    if hashlib.sha256(package).hexdigest() != (ROOT / "dist/GameBoy.bua.sha256").read_text().split()[0]:
        raise ValueError("GameBoy.bua checksum mismatch")
    entries = {p: sources[p] for p in ("README.md", "NOTICE.md", "LICENSE",
               "vendor/h3-sdk/LICENSE", "vendor/h3-sdk/NOTICE", "third_party/gpsp/COPYING",
               "third_party/gnuboy/COPYING", "third_party/gnuboy/docs/CREDITS")}
    entries["GameBoy.bua"] = package
    entries["GBA/H3TEST.gba"] = (ROOT / "dist/GBA/H3TEST.gba").read_bytes()
    OUT.mkdir(parents=True, exist_ok=True)
    files = [archive("BBKH3-GBA-install.zip", entries), archive("BBKH3-GBA-source.zip", sources)]
    sums = "".join(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in files)
    (OUT / "SHA256SUMS.txt").write_bytes(sums.encode("ascii"))
    print(sums)


if __name__ == "__main__":
    main()
