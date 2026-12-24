"""Test release rejection paths without running an installer or publishing."""
import sys
sys.dont_write_bytecode = True
import importlib.util
import json
import shutil
from pathlib import Path
import tempfile
from unittest.mock import patch
import xml.etree.ElementTree as ET

spec = importlib.util.spec_from_file_location("verify_build", Path(__file__).resolve().parents[1] / "scripts/verify-build.py")
gate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gate)
with tempfile.TemporaryDirectory(prefix="Worldbench-release-gate-") as temporary, \
     patch.object(gate, "executable_version", return_value="1.0.0-pre.1") as runtime_version:
    dist = Path(temporary)
    for name in ("Worldbench.exe", "WorldbenchMcp.exe"):
        (dist / name).write_bytes(name.encode())
    report = ET.Element("testsuite")
    for name in sorted(gate.REQUIRED_TESTS):
        ET.SubElement(report, "testcase", name=name, status="run")
    ET.ElementTree(report).write(dist / "release-tests.xml")
    valid = {"version": "1.0.0-pre.1", "source_commit": "a" * 40, "source_clean": True,
             "executable_sha256": gate.digest(dist / "Worldbench.exe"), "mcp_sha256": gate.digest(dist / "WorldbenchMcp.exe"),
             "tests_passed": True, "test_count": len(gate.REQUIRED_TESTS), "test_report_sha256": gate.digest(dist / "release-tests.xml")}
    def run(info, commit="a" * 40, clean=True):
        (dist / "build-info.json").write_text(json.dumps(info))
        return gate.validate(dist, "1.0.0-pre.1", commit, clean)
    def reject(info, **kwargs):
        try: run(info, **kwargs)
        except ValueError: return
        raise AssertionError("invalid release build accepted")
    reject(valid)
    shutil.copytree(Path(__file__).resolve().parents[1] / "keymaps",dist / "keymaps")
    shutil.copytree(Path(__file__).resolve().parents[1] / "languages",dist / "languages")
    assert run(valid)["tests_passed"]
    # All package metadata and file hashes match, but the binary can still be wrong.
    for reported in ("1", "1.0.0-pre.2", None):
        runtime_version.return_value = reported
        reject(valid)
    runtime_version.return_value = valid["version"]
    (dist / "WorldbenchLibrary").mkdir()
    reject(valid)
    (dist / "WorldbenchLibrary").rmdir()
    (dist / "sample.wblib").write_bytes(b"private asset")
    reject(valid)
    (dist / "sample.wblib").unlink()
    (dist / "sample.wbasset").write_bytes(b"named private asset")
    reject(valid)
    (dist / "sample.wbasset").unlink()
    module = dist / "WorldbenchWicked.dll"
    module.write_bytes(b"test dll")
    with_module = {**valid, "wicked_sha256": gate.digest(module)}
    reject(valid)
    reject(with_module)
    shutil.copytree(Path(__file__).resolve().parents[1] / "licenses", dist / "licenses")
    run(with_module)
    module.write_bytes(b"changed dll")
    reject(with_module)
    module.unlink()
    reject(with_module)
    reject(valid, clean=False)
    reject(valid, commit="b" * 40)
    for key, value in {"version": "old", "source_clean": False, "tests_passed": False,
                       "executable_sha256": "bad", "mcp_sha256": "bad", "test_count": 0,
                       "test_report_sha256": "bad"}.items():
        reject({**valid, key: value})
    ET.SubElement(report[0], "skipped")
    ET.ElementTree(report).write(dist / "release-tests.xml")
    reject({**valid, "test_report_sha256": gate.digest(dist / "release-tests.xml")})
    report.remove(report[0])
    ET.ElementTree(report).write(dist / "release-tests.xml")
    reject({**valid, "test_report_sha256": gate.digest(dist / "release-tests.xml"), "test_count": len(report)})
print("PASS release gate checks")
