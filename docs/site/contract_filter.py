#!/usr/bin/env python3
"""Doxygen input filter that merges the contract text into the declarations.

    contract_filter.py FILE            filter one input file for Doxygen
    contract_filter.py --check HEADER...  fail if a contract names nothing

Headers stay signature-only in the source tree. docs/contracts/<header>.md
holds one `## `name`` section per declaration; this filter attaches each
section to its declaration as a Doxygen comment, so a type, function or
constant is documented on its own reference page. A Markdown input only has
its links to the retired per-header contract pages redirected to the header's
file reference.

Section rules, for the page of header H:
  * text before the first `##` documents the file;
  * `## `a`, `b`` documents a, and b refers to it;
  * `## `T.member`` extends the documentation of T;
  * `## Words` is a file-level paragraph with that title.
"""
import re
import sys
from pathlib import Path

CONTRACTS = Path(__file__).resolve().parent.parent / "contracts"
IDENT = r"[A-Za-z_][A-Za-z0-9_]*"
LINK = re.compile(r"\]\(((?:\.\./)*contracts/|)([a-z0-9_]+)\.md\)")
HEADER_LINK = re.compile(r"\]\((?:\.\./)+rmgui/(?:[a-z0-9_]+/)*([a-z0-9_]+\.h)\)")


def contract_path(header):
    return CONTRACTS / (Path(header).stem + ".md")


def redirect(text, beside_contracts):
    """Point links at the header references that replaced the contract pages.

    A bare `name.md` names a contract page only in text that sits beside them.
    """
    def page(m):
        name = m.group(2)
        if (not m.group(1) and not beside_contracts) or name == "index" or \
                not (CONTRACTS / (name + ".md")).exists():
            return m.group(0)
        return "](@ref %s.h)" % name

    return LINK.sub(page, HEADER_LINK.sub(r"](@ref \1)", text))


def parse_contract(path):
    """Return (file text, [(names, title, body)]) for a contract page."""
    lines = path.read_text(encoding="utf-8").split("\n")
    if lines and lines[0].startswith("# "):
        lines = lines[1:]
    sections, current = [], None
    intro = []
    for line in lines:
        if line.startswith("## "):
            heading = line[3:].strip()
            names = re.findall(r"`([^`]+)`", heading)
            current = (names, None if names else heading, [])
            sections.append(current)
        elif current is None:
            intro.append(line)
        else:
            current[2].append(line)
    clean = lambda body: "\n".join(body).strip("\n")
    return clean(intro), [(n, t, clean(b)) for n, t, b in sections]


def code_view(lines):
    """The lines with comments, strings and character literals blanked."""
    out, in_comment = [], False
    for line in lines:
        buf, i = [], 0
        while i < len(line):
            if in_comment:
                end = line.find("*/", i)
                if end < 0:
                    i = len(line)
                else:
                    in_comment, i = False, end + 2
            elif line.startswith("/*", i):
                in_comment, i = True, i + 2
            elif line.startswith("//", i):
                break
            elif line[i] in "\"'":
                quote, j = line[i], i + 1
                while j < len(line) and line[j] != quote:
                    j += 2 if line[j] == "\\" else 1
                buf.append(" ")
                i = j + 1
            else:
                buf.append(line[i])
                i += 1
        out.append("".join(buf))
    return out


TOKEN = re.compile(r"%s|[{}();,=*\[\]]" % IDENT)


def tokens(lines):
    """Identifiers and structural punctuation outside preprocessor lines."""
    code, out, i = code_view(lines), [], 0
    defines = []
    while i < len(code):
        text = code[i]
        if text.lstrip().startswith("#"):
            first, joined = i, text.strip()
            while joined.endswith("\\") and i + 1 < len(code):
                i += 1
                joined = joined[:-1] + " " + code[i].strip()
            m = re.match(r"#\s*define\s+(%s)" % IDENT, joined)
            if m:
                defines.append((m.group(1), first))
        else:
            out += [(m.group(0), i) for m in TOKEN.finditer(text)]
        i += 1
    return out, defines


def matching(toks, i):
    """Index of the token closing the brace opened at toks[i]."""
    depth = 0
    for j in range(i, len(toks)):
        depth += (toks[j][0] == "{") - (toks[j][0] == "}")
        if depth == 0:
            return j
    return len(toks) - 1


def enumerators(toks):
    """Enumerator names and lines in the tokens between an enum's braces."""
    names, depth, fresh = [], 0, True
    for text, line in toks:
        if text in "([":
            depth += 1
        elif text in ")]":
            depth -= 1
        elif text == "," and depth == 0:
            fresh = True
        elif fresh and depth == 0 and re.fullmatch(IDENT, text):
            names.append((text, line))
            fresh = False
        elif text == "=":
            fresh = False
    return names


def declarations(lines):
    """Map each declared name to (first line of its declaration, enumerator?)."""
    toks, defines = tokens(lines)
    found = {}

    def add(name, line, member=False):
        found.setdefault(name, (line, member))

    for name, line in defines:
        add(name, line)
    i = 0
    while i < len(toks):
        line, head, depth, j = toks[i][1], [], 0, i
        function_body = False
        while j < len(toks):
            text = toks[j][0]
            if text == "{" and depth == 0:
                end = matching(toks, j)
                if "enum" in head:
                    for name, at in enumerators(toks[j + 1:end]):
                        add(name, at, True)
                tagged = [h for h in head if re.fullmatch(IDENT, h)]
                if len(tagged) >= 2 and tagged[-2] in ("struct", "union", "enum"):
                    add(tagged[-1], line)
                head.append("{}")
                j = end
                if "(" in head and not {"typedef", "struct", "union", "enum"} & set(head):
                    function_body = True
                    break
            elif text == ";" and depth == 0:
                break
            else:
                depth += (text in "([") - (text in ")]")
                head.append(text)
            j += 1
        words = [h for h in head if re.fullmatch(IDENT, h)]
        if "typedef" in head:
            pointer = re.search(r"\(\s*\*\s*(%s)\s*\)" % IDENT, " ".join(head))
            if pointer:
                add(pointer.group(1), line)
            elif words:
                add(words[-1], line)
        elif head and head[0] in ("struct", "union", "enum") and len(words) >= 2 and "(" not in head:
            add(words[1], line)
        elif "(" in head:
            before = words[: len([h for h in head[: head.index("(")] if re.fullmatch(IDENT, h)])]
            if before:
                add(before[-1], line)
        elif words:
            stop = [head.index(t) for t in "=[" if t in head]
            names = head[: min(stop)] if stop else head
            names = [h for h in names if re.fullmatch(IDENT, h)]
            if names:
                add(names[-1], line)
        i = j + 1
    return found


def comment_block(text, indent):
    pad = indent + " * "
    return [indent + "/**"] + [(pad + l).rstrip() for l in text.split("\n")] + [indent + " */"]


def pop_comment(out):
    """Remove and return the doc comment that ends the output, or None."""
    if not out or not out[-1].rstrip().endswith("*/"):
        return None
    j = len(out) - 1
    while j >= 0 and "/*" not in out[j]:
        j -= 1
    if j < 0 or not out[j].lstrip().startswith("/**"):
        return None
    block = out[j:]
    del out[j:]
    text = "\n".join(block)
    text = re.sub(r"^\s*/\*\*+[ \t]?", "", text)
    text = re.sub(r"[ \t]*\*+/\s*$", "", text)
    return "\n".join(re.sub(r"^\s*\* ?", "", l) for l in text.split("\n")).strip("\n")


def attach(lines, contract):
    """Return the header lines with every matched section attached."""
    intro, sections = contract
    decls = declarations(lines)
    text_for, members, notes, orphans, paragraphs = {}, {}, {}, [], []
    for names, title, body in sections:
        if title:
            paragraphs.append("**%s**\n\n%s" % (title, body))
            continue
        plain = [n for n in names if "." not in n and n in decls]
        owned = [n for n in names if "." in n and n.split(".")[0] in decls]
        if plain:
            text_for.setdefault(plain[0], body)
            for other in plain[1:]:
                notes[other] = "Shares the contract of @ref %s." % plain[0]
        elif owned:
            members.setdefault(owned[0].split(".")[0], []).append((names, body))
        else:
            orphans.append(names)
    for owner, extra in members.items():
        base = text_for.get(owner, "")
        for names, body in extra:
            label = ", ".join("`%s`" % n for n in names)
            base += ("\n\n" if base else "") + "**%s**\n\n%s" % (label, body)
        text_for[owner] = base
    for name, note in notes.items():
        text_for.setdefault(name, note)

    inserts = {}
    for name, body in text_for.items():
        inserts.setdefault(decls[name][0], []).append(body)
    out = []
    file_text = "\n\n".join(p for p in [intro] + paragraphs if p)
    if file_text:
        out += comment_block("@file\n" + file_text, "") + [""]
    for i, line in enumerate(lines):
        if i in inserts:
            indent = re.match(r"\s*", line).group(0)
            existing = pop_comment(out)
            joined = "\n\n".join(([existing] if existing else []) + inserts[i])
            out += comment_block(joined, indent)
        out.append(line)
    return out, orphans


def filter_header(path):
    lines = Path(path).read_text(encoding="utf-8").split("\n")
    page = contract_path(path)
    if not page.exists():
        return "\n".join(lines)
    out, _ = attach(lines, parse_contract(page))
    return redirect("\n".join(out), True)


def check(paths):
    bad = 0
    seen = set()
    for path in paths:
        page = contract_path(path)
        seen.add(page.name)
        if not page.exists():
            continue
        lines = Path(path).read_text(encoding="utf-8").split("\n")
        _, orphans = attach(lines, parse_contract(page))
        for names in orphans:
            print("contract %s: `%s` names no declaration in %s" %
                  (page.name, "`, `".join(names), Path(path).name), file=sys.stderr)
            bad += 1
    for page in sorted(CONTRACTS.glob("*.md")):
        if page.name != "index.md" and page.name not in seen:
            print("contract %s: no public header %s.h" % (page.name, page.stem), file=sys.stderr)
            bad += 1
    return 1 if bad else 0


def main(argv):
    if len(argv) >= 2 and argv[1] == "--check":
        return check(argv[2:])
    if len(argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    path = Path(argv[1])
    if path.suffix == ".md":
        sys.stdout.write(redirect(path.read_text(encoding="utf-8"),
                                  path.resolve().parent == CONTRACTS))
    else:
        sys.stdout.write(filter_header(path))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
