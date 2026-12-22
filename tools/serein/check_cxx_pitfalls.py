#!/usr/bin/env python3
"""Fail when Serein C++ trips pitfalls that only a strict compiler reports.

Every rule is narrow on purpose: a clean tree must stay silent, so a check
only fires on a shape that cannot compile anywhere else.
"""

import argparse
import bisect
import re
import sys
from pathlib import Path

from check_file_size import list_files

HERE = Path(__file__).resolve().parent
SOURCE_ROOT = "Telegram/SourceFiles/"
OWNED = "Telegram/SourceFiles/serein/"
SUFFIXES = (".h", ".hpp", ".cpp")

RAW_PREFIX = re.compile(r'[rRuU]{0,2}"')
EVENT = re.compile(
    r"namespace\s+(?P<nsname>[A-Za-z_]\w*(?:\s*::\s*[A-Za-z_]\w*)*)\s*\{"
    r"|namespace\s*\{"
    r"|(?P<kw>class|struct)\s+(?P<name>[A-Za-z_]\w*)\s*"
    r"(?P<tail>(?:final\s*)?(?::[^;{}]*)?)(?P<end>[{;])"
    r"|[{]"
    r"|[}]"
)
USE = re.compile(r"(?<![.\w:~>])([A-Za-z_]\w*)\s*(?:\(|::)")
USING_DIRECTIVE = re.compile(r"\busing\s+namespace\s+([\w:]+)\s*;")
USING_DECLARATION = re.compile(r"\busing\s+([\w:]+)\s*;")
CALL = re.compile(r"(?<![.\w:~>])([A-Za-z_]\w*)\s*\(")
MAKE = re.compile(r"\bmake_(?:unique|shared)\s*<\s*([A-Za-z_][\w:<>, ]*?)\s*>")
ACCESS = re.compile(r"\b(public|protected|private)\s*(?:slots\s*|signals\s*)?:")
CONSTEXPR = re.compile(r"\bconstexpr\b")
KEYWORDS = frozenset(
    (
        "if",
        "else",
        "for",
        "while",
        "do",
        "switch",
        "case",
        "return",
        "new",
        "delete",
        "sizeof",
        "static_cast",
        "const_cast",
        "reinterpret_cast",
        "dynamic_cast",
        "throw",
        "catch",
        "operator",
        "template",
        "typename",
        "decltype",
        "noexcept",
        "static_assert",
        "requires",
        "alignof",
        "typeid",
        "this",
    )
)
BANNED_INITIALIZERS = (
    (re.compile(r'(?:u8|u|U)?R?"(?:[^"\\]|\\.)*"\s*_q\b'), "a QString user literal"),
    (re.compile(r"\bQStringLiteral\s*\("), "QStringLiteral()"),
    (re.compile(r"\bQString\s*\("), "QString()"),
    (re.compile(r"\bQString::fromUtf8\s*\("), "QString::fromUtf8()"),
    (re.compile(r"\bQByteArray\s*\("), "QByteArray()"),
)


def blank(text):
    """Return the text with literals blanked and with only comments blanked.

    Both results keep the length and the line breaks of the input, so an
    offset found in one can be reused in the other.
    """
    code = []
    keep = []
    index = 0
    size = len(text)
    while index < size:
        char = text[index]
        if char == "/" and text.startswith("//", index):
            stop = text.find("\n", index)
            stop = size if stop < 0 else stop
            piece = " " * (stop - index)
            code.append(piece)
            keep.append(piece)
            index = stop
        elif char == "/" and text.startswith("/*", index):
            stop = text.find("*/", index + 2)
            stop = size if stop < 0 else stop + 2
            piece = "".join("\n" if c == "\n" else " " for c in text[index:stop])
            code.append(piece)
            keep.append(piece)
            index = stop
        elif char in "\"'" or (char in "rRuU" and _opens_raw(text, index)):
            if _digit_separator(text, index):
                code.append(char)
                keep.append(char)
                index += 1
                continue
            stop = _literal_end(text, index)
            literal = text[index:stop]
            code.append("".join("\n" if c == "\n" else " " for c in literal))
            keep.append(literal)
            index = stop
        else:
            code.append(char)
            keep.append(char)
            index += 1
    return "".join(code), "".join(keep)


def _opens_raw(text, index):
    match = RAW_PREFIX.match(text, index)
    if not match:
        return False
    if index and (text[index - 1].isalnum() or text[index - 1] == "_"):
        return False
    return text.startswith("(", match.end())


def _digit_separator(text, index):
    """Tell a digit separator such as 10'000 from the start of a literal."""
    if text[index] != "'" or index == 0:
        return False
    previous = text[index - 1]
    following = text[index + 1] if index + 1 < len(text) else ""
    return previous.isalnum() and following.isdigit()


def _literal_end(text, index):
    if text[index] in "rRuU":
        match = RAW_PREFIX.match(text, index)
        open_paren = text.index("(", match.end())
        delimiter = text[match.end() : open_paren]
        stop = text.find(f'){delimiter}"', open_paren)
        return len(text) if stop < 0 else stop + len(delimiter) + 2
    quote = text[index]
    cursor = index + 1
    while cursor < len(text):
        if text[cursor] == "\\":
            cursor += 2
            continue
        if text[cursor] == quote:
            return cursor + 1
        if text[cursor] == "\n":
            return cursor
        cursor += 1
    return len(text)


class LineIndex:
    def __init__(self, text):
        self._starts = [0]
        for offset, char in enumerate(text):
            if char == "\n":
                self._starts.append(offset + 1)

    def line(self, offset):
        return bisect.bisect_right(self._starts, offset)


def _namespace_path(stack):
    parts = []
    for kind, part in stack:
        if kind == "ns":
            parts.extend(part)
    return tuple(parts)


def _namespace_only(stack):
    return all(kind in ("ns", "anon") for kind, _ in stack)


def _no_class_scope(stack):
    return not any(kind == "class" for kind, _ in stack)


class Timeline:
    """The scope stack that applies at every offset of a file."""

    def __init__(self):
        self._offsets = []
        self._stacks = []

    def add(self, offset, stack):
        self._offsets.append(offset)
        self._stacks.append(stack)

    def at(self, offset):
        position = bisect.bisect_right(self._offsets, offset) - 1
        if position < 0:
            return ()
        return self._stacks[position]


def scan(code):
    """Walk the declarations of one file.

    Returns the class events and a timeline of the scope stack. The timeline
    holds an entry at the start and at the end of every token that changes
    the stack, so an offset inside a body reads the scope of that body. A
    namespace block keeps its parts in one entry, so one closing brace pops
    all of them.
    """
    events = []
    timeline = Timeline()
    stack = []
    for match in EVENT.finditer(code):
        offset = match.start()
        timeline.add(offset, tuple(stack))
        if match.group("nsname") is not None:
            parts = tuple(part.strip() for part in match.group("nsname").split("::"))
            stack.append(("ns", parts))
            timeline.add(match.end(), tuple(stack))
            continue
        if match.group("kw") is None:
            if match.group(0).startswith("namespace"):
                stack.append(("anon", ()))
            elif match.group(0) == "{":
                stack.append(("block", ()))
            elif stack:
                stack.pop()
            timeline.add(match.end(), tuple(stack))
            continue
        before = code[max(0, offset - 16) : offset]
        if re.search(r"\b(enum|friend)\s*$", before):
            if match.group("end") == "{":
                stack.append(("block", ()))
                timeline.add(match.end(), tuple(stack))
            continue
        is_definition = match.group("end") == "{"
        events.append(
            {
                "name": match.group("name"),
                "keyword": match.group("kw"),
                "path": _namespace_path(stack),
                "offset": offset,
                "body": match.end() - 1 if is_definition else -1,
                "definition": is_definition,
                "scoped": _namespace_only(stack),
                "anon": any(kind == "anon" for kind, _ in stack),
            }
        )
        if is_definition:
            stack.append(("class", (match.group("name"),)))
            timeline.add(match.end(), tuple(stack))
    return events, timeline


def matching_brace(code, start):
    depth = 0
    for index in range(start, len(code)):
        if code[index] == "{":
            depth += 1
        elif code[index] == "}":
            depth -= 1
            if depth == 0:
                return index
    return len(code)


def sealed_constructors(body, name, default_access):
    """Tell whether every constructor of the class sits outside public.

    Only tokens at the top level of the class body count, so a call inside
    a member function cannot pass for a constructor declaration.
    """
    pattern = re.compile(
        r"(?P<access>public|protected|private)\s*(?:slots\s*|signals\s*)?:"
        rf"|(?:(?:\[\[[^\]]*\]\]\s*)|(?:explicit\s+|constexpr\s+|inline\s+"
        rf"|noexcept\s+)*)(?P<ctor>{re.escape(name)})\s*\("
    )
    access = default_access
    found = False
    depth = 0
    cursor = 1
    for match in pattern.finditer(body):
        depth += body.count("{", cursor, match.start())
        depth -= body.count("}", cursor, match.start())
        cursor = match.start()
        if depth:
            continue
        if match.group("access"):
            access = match.group("access")
            continue
        found = True
        if access == "public":
            return False
    if not found:
        return False
    return not re.search(r"\bfriend\b", body)


def load(root):
    index = {
        "definitions": {},
        "declarations": {},
        "sealed": {},
        "global_types": set(),
        "global_names": set(),
        "directives": set(),
        "imports": set(),
        "files": {},
    }
    for name in sources(root):
        path = Path(root) / name
        if not path.is_file():
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        code, keep = blank(text)
        events, timeline = scan(code)
        owned = name.startswith(OWNED)
        index["files"][name] = {
            "code": code,
            "keep": keep,
            "events": events,
            "timeline": timeline,
            "lines": LineIndex(text),
            "owned": owned,
        }
        for event in events:
            if not event["scoped"] or event["anon"]:
                continue
            bucket = "definitions" if event["definition"] else "declarations"
            index[bucket].setdefault(event["name"], set()).add(event["path"])
            if not event["path"]:
                index["global_types"].add(event["name"])
        for match in CALL.finditer(code):
            if match.group(1) in KEYWORDS:
                continue
            scope = timeline.at(match.start())
            if _namespace_only(scope) and not _namespace_path(scope):
                index["global_names"].add(match.group(1))
        for event in events:
            if not event["definition"]:
                continue
            body = code[event["body"] : matching_brace(code, event["body"])]
            default = "public" if event["keyword"] == "struct" else "private"
            sealed = sealed_constructors(body, event["name"], default)
            index["sealed"].setdefault(event["name"], []).append(sealed)
        if not owned:
            continue
        for directive in USING_DIRECTIVE.findall(code):
            index["directives"].add(tuple(directive.split("::")))
        for declaration in USING_DECLARATION.findall(code):
            index["imports"].add(tuple(declaration.split("::")))
    return index


def sources(root):
    for name in list_files(root):
        if name.startswith(SOURCE_ROOT) and name.endswith(SUFFIXES):
            yield name


def check_shadowed_declarations(index):
    problems = []
    for name, data in index["files"].items():
        if not data["owned"]:
            continue
        for event in data["events"]:
            if event["definition"] or not event["scoped"] or event["anon"]:
                continue
            path = event["path"]
            if not path:
                continue
            if path in index["definitions"].get(event["name"], set()):
                continue
            if event["name"] not in index["global_types"]:
                continue
            line = data["lines"].line(event["offset"])
            problems.append(
                f"{name}:{line}: 'class {event['name']};' inside namespace "
                f"{'::'.join(path)} declares a name that only exists globally"
            )
    return problems


def check_sealed_constructors(index):
    sealed = {name for name, flags in index["sealed"].items() if all(flags)}
    problems = []
    for name, data in index["files"].items():
        if not data["owned"]:
            continue
        for match in MAKE.finditer(data["code"]):
            target = match.group(1).split("::")[-1].split("<")[0].strip()
            if target not in sealed:
                continue
            line = data["lines"].line(match.start())
            problems.append(
                f"{name}:{line}: make_unique/make_shared of {target}, whose "
                "constructors are not public"
            )
    return problems


def _initializer_start(code, start):
    """Find the '=' or '{' that opens the initializer of a constexpr variable.

    A '(' before either one marks a constexpr function or a direct
    initializer, and both stay out of this check.
    """
    depth = 0
    for index in range(start, len(code)):
        char = code[index]
        if char == "[":
            depth += 1
        elif char == "]":
            depth = max(0, depth - 1)
        elif depth:
            continue
        elif char == "(":
            return None
        elif char in "={":
            return index
        elif char == ";":
            return None
    return None


def _statement_end(code, start):
    depth = 0
    for index in range(start, len(code)):
        char = code[index]
        if char in "([{":
            depth += 1
        elif char in ")]}":
            if depth == 0:
                return index
            depth -= 1
        elif char == ";" and depth == 0:
            return index
    return len(code)


def check_constexpr_initializers(index):
    problems = []
    for name, data in index["files"].items():
        if not data["owned"]:
            continue
        code = data["code"]
        keep = data["keep"]
        for match in CONSTEXPR.finditer(code):
            before = code[max(0, match.start() - 16) : match.start()]
            if re.search(r"\bif\s*$", before):
                continue
            start = _initializer_start(code, match.end())
            if start is None:
                continue
            initializer = keep[start : _statement_end(code, start)]
            for pattern, label in BANNED_INITIALIZERS:
                if pattern.search(initializer):
                    line = data["lines"].line(match.start())
                    problems.append(
                        f"{name}:{line}: constexpr initialized with {label}, "
                        "which is not a constant expression"
                    )
                    break
    return problems


def _prefixes(path):
    return {path[:size] for size in range(1, len(path) + 1)}


def _nested(left, right):
    """Tell whether one namespace path contains the other."""
    size = min(len(left), len(right))
    return left[:size] == right[:size]


def _own_symbols(index):
    symbols = {}
    for data in index["files"].values():
        if not data["owned"]:
            continue
        for event in data["events"]:
            path = event["path"]
            if not event["scoped"] or event["anon"] or not path or path[0] != "Serein":
                continue
            symbols.setdefault(event["name"], set()).add(path)
        for match in CALL.finditer(data["code"]):
            if match.group(1) in KEYWORDS:
                continue
            scope = data["timeline"].at(match.start())
            if not scope or not _namespace_only(scope):
                continue
            path = _namespace_path(scope)
            if not path or path[0] != "Serein":
                continue
            symbols.setdefault(match.group(1), set()).add(path)
    return symbols


def _file_declarations(data):
    """Names the file itself declares at namespace scope."""
    names = {event["name"] for event in data["events"]}
    for match in CALL.finditer(data["code"]):
        if _namespace_only(data["timeline"].at(match.start())):
            names.add(match.group(1))
    return names


def check_unqualified_names(index):
    """Report names that only exist in a namespace the use site cannot see.

    The check stays a warning: an unqualified call may still resolve through
    argument-dependent lookup or a declaration this scan cannot see.
    """
    symbols = _own_symbols(index)
    problems = []
    for name, data in index["files"].items():
        if not data["owned"] or not name.endswith(".cpp"):
            continue
        code = data["code"]
        text = data["keep"]
        local = _file_declarations(data)
        for match in USE.finditer(code):
            symbol = match.group(1)
            if symbol in KEYWORDS or symbol in local:
                continue
            paths = symbols.get(symbol)
            if not paths or len(paths) != 1:
                continue
            symbol_path = next(iter(paths))
            scope = data["timeline"].at(match.start())
            if not scope or not _no_class_scope(scope):
                continue
            current = _namespace_path(scope)
            if not current or current[0] != "Serein":
                continue
            if _nested(symbol_path, current):
                continue
            if symbol in index["global_names"] or symbol in index["global_types"]:
                continue
            if any(directive in _prefixes(symbol_path) for directive in index["directives"]):
                continue
            if (*symbol_path, symbol) in index["imports"]:
                continue
            if "::".join(symbol_path) in text:
                continue
            line = data["lines"].line(match.start())
            problems.append(
                f"{name}:{line}: '{symbol}' resolves only to "
                f"{'::'.join(symbol_path)}, which namespace "
                f"{'::'.join(current)} cannot see"
            )
    return problems


def find_problems(root):
    index = load(root)
    return (
        check_shadowed_declarations(index)
        + check_sealed_constructors(index)
        + check_constexpr_initializers(index)
    )


def find_warnings(root):
    return check_unqualified_names(load(root))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", default=str(HERE.parents[1]))
    args = parser.parse_args(argv)
    try:
        index = load(args.root)
    except (OSError, ValueError) as error:
        print(f"cannot read sources: {error}", file=sys.stderr)
        return 2
    problems = (
        check_shadowed_declarations(index)
        + check_sealed_constructors(index)
        + check_constexpr_initializers(index)
    )
    for warning in check_unqualified_names(index):
        print(f"warning: {warning}", file=sys.stderr)
    for problem in problems:
        print(problem)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
