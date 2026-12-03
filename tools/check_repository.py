"""Check local documentation links, JSON syntax, and repository text hygiene.

This standard-library tool does not test simulator behavior, external URLs,
Markdown anchors, YAML semantics, English grammar, or security properties.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import xml.etree.ElementTree as ET
from pathlib import Path
from urllib.parse import unquote, urlsplit


# Exact historical PowerShell JSON bytes; do not rewrite these evidence files.
HISTORICAL_NO_FINAL_NEWLINE = {
    'docs/experiments/evidence/SN-021-authority-20260923T181007Z-5ea89d5e5418-inventory.json':
        'a9d1fb5cb760095e02bbf2b659234ecfd4626ddb2d4986a7f1779f1d92b45f2f',
    'docs/experiments/evidence/SN-021-authority-20260923T181316Z-efaafa2e88f4-inventory.json':
        '9ffcb3d637249c4ed113b0b0980449230ac027b4a451b29ef403614ecf2812a9',
    'docs/experiments/evidence/SN-021-authority-20260923T181316Z-efaafa2e88f4-probe.json':
        '4a824704225a2b31ce47ca4d24270fd7cf654d666f801dc0b8ce83406aea40c2',
    'docs/experiments/evidence/SN-021-authority-20260923T181603Z-bf15616619f3-inventory.json':
        'df6cbf9ec5219212df639570a31775119f8c44ad3e2a5d4633f6d090e0cabae6',
    'docs/experiments/evidence/SN-021-authority-20260923T181603Z-bf15616619f3-probe.json':
        'cb55bfa3187e71469cf8d070202e34b36bafc7b6ee4b345d39fb7fd80036b8e8',
    'docs/experiments/evidence/SN-021-authority-20260923T182111Z-9cd8f661f940-inventory.json':
        'cb62587ba70ee69c89cc9f18360b8fd21f82038a100b3d0d3a35ceebc92af9b1',
    'docs/experiments/evidence/SN-021-authority-20260923T182111Z-9cd8f661f940-probe.json':
        '06a3955016c403f116a15ea796b9fe5a394794a5636167fd611cd06405e35afe',
}

ROOT = Path(__file__).resolve().parents[1]
EXCLUDED = {
    ".git", ".claude", ".codex", ".agents", ".private", ".vs", ".vscode",
    "build", "out", "dist", ".venv", "venv", "__pycache__",
    ".cache", ".pytest_cache", "node_modules",
}
TEXT_SUFFIXES = {".md", ".json", ".yml", ".yaml", ".py", ".cmake", ".txt", ".cpp", ".c", ".h", ".hpp", ".cir", ".ld", ".repl"}
TEXT_NAMES = {"LICENSE", ".gitignore", ".gitattributes", ".editorconfig", "spinit"}
REQUIRED = {
    "README.md", "AGENTS.md", "LICENSE", "CONTRIBUTING.md", "SECURITY.md",
    "CHANGELOG.md", "CMakeLists.txt", "CMakePresets.json", "docs/README.md",
    "docs/planning/CURRENT.md", "docs/planning/BACKLOG.md",
    "docs/planning/ROADMAP.md", "docs/architecture/README.md",
    "docs/decisions/README.md", ".github/workflows/ci.yml",
}
LINK = re.compile(r"!?\[[^\]\n]*\]\((<[^>]+>|[^\s)]+)(?:\s+\"[^\"]*\")?\)")
FENCE = re.compile(r"^\s*(`{3,}|~{3,})")


def source_files() -> list[Path]:
    files = []
    for directory, children, names in os.walk(ROOT, followlinks=False):
        children[:] = sorted(
            name for name in children
            if name not in EXCLUDED and not (Path(directory) / name).is_symlink()
        )
        for name in sorted(names):
            path = Path(directory) / name
            if path.is_symlink():
                continue
            if path.suffix in TEXT_SUFFIXES or name in TEXT_NAMES:
                files.append(path)
    return files


def check_markdown(path: Path, content: str, errors: list[str]) -> None:
    relative = path.relative_to(ROOT).as_posix()
    fence = None
    for number, line in enumerate(content.splitlines(), 1):
        marker = FENCE.match(line)
        if marker:
            token = marker.group(1)
            if fence is None:
                fence = token
            elif token[0] == fence[0] and len(token) >= len(fence):
                fence = None
            continue
        if fence is not None:
            continue
        # Inline code may document syntax that is not an actual Markdown link.
        visible = re.sub(r"`+[^`]*`+", "", line)
        for match in LINK.finditer(visible):
            target = match.group(1).strip("<>")
            parsed = urlsplit(target)
            if parsed.scheme or parsed.netloc or not parsed.path:
                continue
            local_path = unquote(parsed.path)
            if local_path.startswith("/"):
                errors.append(f"{relative}:{number}: use a relative repository link")
                continue
            destination = (path.parent / local_path).resolve()
            if not destination.is_relative_to(ROOT):
                errors.append(f"{relative}:{number}: link escapes repository: {target}")
            elif not destination.exists():
                errors.append(f"{relative}:{number}: missing link target: {target}")
    if fence is not None:
        errors.append(f"{relative}: unclosed Markdown fence")


def check_translations(errors: list[str]) -> None:
    """Every text of resources/translations/*.ts is translated, with the same placeholders."""
    placeholder = re.compile(r"%(?:\d|n)")
    for path in sorted((ROOT / "resources" / "translations").glob("*.ts")):
        relative = path.relative_to(ROOT).as_posix()
        try:
            root = ET.parse(path).getroot()
        except ET.ParseError as error:
            errors.append(f"{relative}: invalid XML: {error}")
            continue
        for context in root.iter("context"):
            for message in context.iter("message"):
                source = message.findtext("source") or ""
                translation = message.find("translation")
                forms = [] if translation is None else (
                    [f.text or "" for f in translation.iter("numerusform")] or [translation.text or ""])
                label = f"{relative}: {context.findtext('name')}: {source[:50]!r}"
                if translation is None or translation.get("type") in ("unfinished", "obsolete", "vanished")                         or not all(forms):
                    errors.append(f"{label}: not translated")
                    continue
                for form in forms:
                    if sorted(set(placeholder.findall(form))) != sorted(set(placeholder.findall(source))):
                        errors.append(f"{label}: placeholders differ in the translation")


GUIDE_SOURCE = re.compile(r"<!-- source: (\S+) sha256 ([0-9a-f]{64}) -->")


def guide_hash(path: Path) -> str:
    """SHA-256 of a guide's text with LF line ends (the same on every checkout)."""
    return hashlib.sha256(path.read_bytes().replace(b"\r\n", b"\n")).hexdigest()


def check_guide_translations(errors: list[str]) -> None:
    """Each translated user guide names its English source and that source's hash:
    a change of the English text fails here until the translation follows it."""
    english = ROOT / "docs" / "user"
    for path in sorted(english.glob("*/*.md")):
        relative = path.relative_to(ROOT).as_posix()
        match = GUIDE_SOURCE.search(path.read_text(encoding="utf-8").split("\n", 1)[0])
        if not match:
            errors.append(f"{relative}: first line must be <!-- source: GUIDE.md sha256 HASH -->")
            continue
        source = english / match.group(1)
        if not source.is_file():
            errors.append(f"{relative}: source {match.group(1)} not found in docs/user")
        elif guide_hash(source) != match.group(2):
            errors.append(f"{relative}: docs/user/{match.group(1)} changed; update the translation, then its "
                          f"first line to <!-- source: {match.group(1)} sha256 {guide_hash(source)} -->")


def main() -> int:
    errors: list[str] = []
    check_translations(errors)
    check_guide_translations(errors)
    for required in sorted(REQUIRED):
        if not (ROOT / required).is_file():
            errors.append(f"Missing required file: {required}")

    files = source_files()
    for path in files:
        relative = path.relative_to(ROOT).as_posix()
        try:
            raw = path.read_bytes()
            content = raw.decode("utf-8")
        except (OSError, UnicodeError) as error:
            errors.append(f"{relative}: cannot read UTF-8 text: {error}")
            continue
        if raw.startswith(b"\xef\xbb\xbf"):
            errors.append(f"{relative}: remove UTF-8 BOM")
        if "\x00" in content:
            errors.append(f"{relative}: unexpected NUL byte")
        # Third-party source kept byte for byte as upstream ships it, its
        # whitespace too: Optiboot (SN-261), lwIP (SN-268).
        if relative.startswith("third_party/optiboot/") and relative != "third_party/optiboot/README.md":
            continue
        if relative.startswith("third_party/lwip/") and relative != "third_party/lwip/README.md":
            continue
        # Eigen 3.4.0 (E-13, SN-312), the modules used, kept as upstream ships them.
        if relative.startswith("third_party/eigen/"):
            continue
        # The Khronos OpenCL headers (E-13, SN-314), for the bench only.
        if relative.startswith("third_party/opencl-headers/"):
            continue
        if content and not content.endswith("\n"):
            if HISTORICAL_NO_FINAL_NEWLINE.get(relative) != hashlib.sha256(raw).hexdigest():
                errors.append(f"{relative}: missing final newline")
        for number, line in enumerate(content.splitlines(), 1):
            if line != line.rstrip() and not (
                path.suffix == ".md" and line.endswith("  ") and not line.endswith("   ")
            ):
                errors.append(f"{relative}:{number}: trailing whitespace")
        if path.suffix == ".md":
            check_markdown(path, content, errors)
        if path.suffix == ".json":
            try:
                json.loads(content)
            except (ValueError, RecursionError) as error:
                errors.append(f"{relative}: invalid JSON: {error}")

    if errors:
        print("Repository check failed:")
        for error in errors:
            print(f"- {error}")
        return 1
    print(f"Repository check passed ({len(files)} text files). No simulator tests were run.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
