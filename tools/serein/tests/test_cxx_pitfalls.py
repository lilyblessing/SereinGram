import contextlib
import io
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import check_cxx_pitfalls

HEADER = "Telegram/SourceFiles/serein/filters/x.h"
SOURCE = "Telegram/SourceFiles/serein/filters/x.cpp"


class CxxPitfallsTest(unittest.TestCase):
    def setUp(self):
        self._temp = tempfile.TemporaryDirectory()
        self.root = Path(self._temp.name)
        subprocess.run(["git", "init", "-q"], cwd=self.root, check=True)

    def tearDown(self):
        self._temp.cleanup()

    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def problems(self):
        return check_cxx_pitfalls.find_problems(self.root)

    def warnings(self):
        return check_cxx_pitfalls.find_warnings(self.root)


class ShadowedDeclarationTest(CxxPitfallsTest):
    def test_flags_declaration_inside_a_foreign_namespace(self):
        self.write(
            "Telegram/SourceFiles/data/data_peer.h",
            "class PeerData {\n};\n",
        )
        self.write(HEADER, "namespace Data {\nclass PeerData;\n}\n")
        found = self.problems()
        self.assertEqual(len(found), 1, found)
        self.assertIn("serein/filters/x.h:2", found[0])
        self.assertIn("PeerData", found[0])

    def test_accepts_a_declaration_of_a_real_namespace_member(self):
        self.write(
            "Telegram/SourceFiles/data/data_session.h",
            "namespace Data {\nclass Session {\n};\n}\n",
        )
        self.write(HEADER, "namespace Data {\nclass Session;\n}\n")
        self.assertEqual(self.problems(), [])

    def test_accepts_a_nested_namespace_member(self):
        self.write(
            "Telegram/SourceFiles/ui/ui.h",
            "namespace Ui {\nnamespace Menu {\nstruct MenuCallback {\n};\n}\n}\n",
        )
        self.write(HEADER, "namespace Ui::Menu {\nstruct MenuCallback;\n}\n")
        self.assertEqual(self.problems(), [])

    def test_flags_a_declaration_in_a_nested_namespace_block(self):
        self.write(
            "Telegram/SourceFiles/data/data_peer.h",
            "class PeerData {\n};\n",
        )
        self.write(HEADER, "namespace Data {\nnamespace Inner {\nclass PeerData;\n}\n}\n")
        found = self.problems()
        self.assertEqual(len(found), 1, found)
        self.assertIn("Data::Inner", found[0])

    def test_ignores_braces_inside_comments_and_strings(self):
        self.write(
            "Telegram/SourceFiles/data/data_peer.h",
            "class PeerData {\n};\n",
        )
        self.write(
            HEADER,
            "// namespace Data { class PeerData; }\n"
            'const auto kText = "namespace Data { class PeerData; }";\n'
            "namespace Data {\nclass PeerData;\n}\n",
        )
        found = self.problems()
        self.assertEqual(len(found), 1, found)
        self.assertIn("serein/filters/x.h:4", found[0])

    def test_ignores_a_declaration_in_an_anonymous_namespace(self):
        self.write(
            "Telegram/SourceFiles/data/data_peer.h",
            "class PeerData {\n};\n",
        )
        self.write(HEADER, "namespace {\nclass PeerData;\n}\n")
        self.assertEqual(self.problems(), [])

    def test_ignores_an_upstream_declaration(self):
        self.write(
            "Telegram/SourceFiles/data/data_peer.h",
            "class PeerData {\n};\n",
        )
        self.write(
            "Telegram/SourceFiles/api/api_peer.h",
            "namespace Data {\nclass PeerData;\n}\n",
        )
        self.assertEqual(self.problems(), [])


class SealedConstructorTest(CxxPitfallsTest):
    def build(self, header, source=None):
        self.write(HEADER, header)
        self.write(
            SOURCE,
            source
            or (
                "namespace Serein::Filters {\n"
                "void Go() {\n"
                "\tauto p = std::make_unique<LocalBlocked>(1);\n"
                "}\n"
                "}\n"
            ),
        )

    def test_flags_a_private_constructor(self):
        self.build(
            "namespace Serein::Filters {\n"
            "class LocalBlocked final {\n"
            "public:\n"
            "\tstatic int For();\n"
            "private:\n"
            "\texplicit LocalBlocked(int x);\n"
            "};\n"
            "}\n"
        )
        found = self.problems()
        self.assertEqual(len(found), 1, found)
        self.assertIn("LocalBlocked", found[0])

    def test_flags_a_protected_constructor(self):
        self.build(
            "namespace Serein::Filters {\n"
            "class LocalBlocked final {\n"
            "protected:\n"
            "\texplicit LocalBlocked(int x);\n"
            "};\n"
            "}\n"
        )
        self.assertEqual(len(self.problems()), 1)

    def test_flags_make_shared_of_a_qualified_name(self):
        self.build(
            "namespace Serein::Filters {\n"
            "class LocalBlocked final {\n"
            "private:\n"
            "\texplicit LocalBlocked(int x);\n"
            "};\n"
            "}\n",
            source=(
                "namespace Serein::Filters {\n"
                "void Go() {\n"
                "\tauto p = std::make_shared<Serein::Filters::LocalBlocked>(1);\n"
                "}\n"
                "}\n"
            ),
        )
        self.assertEqual(len(self.problems()), 1)

    def test_accepts_a_public_constructor(self):
        self.build(
            "namespace Serein::Filters {\n"
            "class LocalBlocked final {\n"
            "public:\n"
            "\texplicit LocalBlocked(int x);\n"
            "};\n"
            "}\n"
        )
        self.assertEqual(self.problems(), [])

    def test_accepts_a_class_with_a_public_and_a_private_constructor(self):
        self.build(
            "namespace Serein::Filters {\n"
            "class LocalBlocked final {\n"
            "public:\n"
            "\tLocalBlocked();\n"
            "private:\n"
            "\texplicit LocalBlocked(int x);\n"
            "};\n"
            "}\n"
        )
        self.assertEqual(self.problems(), [])

    def test_accepts_a_class_without_a_declared_constructor(self):
        self.build(
            "namespace Serein::Filters {\nclass LocalBlocked final {\n\tint _x = 0;\n};\n}\n"
        )
        self.assertEqual(self.problems(), [])

    def test_accepts_a_friend_covered_class(self):
        self.build(
            "namespace Serein::Filters {\n"
            "class LocalBlocked final {\n"
            "\tfriend class Maker;\n"
            "private:\n"
            "\texplicit LocalBlocked(int x);\n"
            "};\n"
            "}\n"
        )
        self.assertEqual(self.problems(), [])

    def test_ignores_a_call_named_like_the_constructor(self):
        self.build(
            "namespace Serein::Filters {\n"
            "class LocalBlocked final {\n"
            "public:\n"
            "\tint Make() {\n"
            "\t\tconst auto v = LocalBlocked(1);\n"
            "\t\treturn v.Size();\n"
            "\t}\n"
            "\tint Size() const;\n"
            "private:\n"
            "\texplicit LocalBlocked(int x);\n"
            "};\n"
            "}\n"
        )
        self.assertEqual(len(self.problems()), 1)

    def test_ignores_an_upstream_use_site(self):
        self.write(
            HEADER,
            "namespace Serein::Filters {\n"
            "class LocalBlocked final {\n"
            "private:\n"
            "\texplicit LocalBlocked(int x);\n"
            "};\n"
            "}\n",
        )
        self.write(
            "Telegram/SourceFiles/ui/box.cpp",
            "void Go() {\n\tauto p = std::make_unique<LocalBlocked>(1);\n}\n",
        )
        self.assertEqual(self.problems(), [])


class ConstexprInitializerTest(CxxPitfallsTest):
    def check(self, body):
        self.write(SOURCE, f"namespace Serein::Links {{\n{body}}}\n")
        return self.problems()

    def test_flags_a_qstring_user_literal(self):
        found = self.check('constexpr auto kBad = u"telegram.org"_q;\n')
        self.assertEqual(len(found), 1, found)
        self.assertIn("QString user literal", found[0])

    def test_flags_a_plain_qstring_user_literal(self):
        self.assertEqual(len(self.check('constexpr auto kBad = "x"_q;\n')), 1)

    def test_flags_qstring_literal(self):
        found = self.check('static constexpr auto kBad = QStringLiteral("x");\n')
        self.assertEqual(len(found), 1, found)
        self.assertIn("QStringLiteral", found[0])

    def test_flags_a_qstring_constructor(self):
        self.assertEqual(len(self.check("constexpr auto kBad = QString(1);\n")), 1)

    def test_flags_from_utf8(self):
        self.assertEqual(len(self.check('constexpr auto kBad = QString::fromUtf8("x");\n')), 1)

    def test_flags_a_qbytearray(self):
        self.assertEqual(len(self.check('constexpr auto kBad = QByteArray("x");\n')), 1)

    def test_flags_a_banned_initializer_inside_a_braced_array(self):
        found = self.check('constexpr auto kBad = std::array{\n\tu"a"_q,\n};\n')
        self.assertEqual(len(found), 1, found)

    def test_accepts_a_constant_initializer(self):
        self.assertEqual(self.check("constexpr auto kOk = 5;\n"), [])

    def test_accepts_a_non_constexpr_qstring_table(self):
        self.assertEqual(self.check('const auto kOk = std::array{\n\tu"a"_q,\n};\n'), [])

    def test_accepts_a_constexpr_function(self):
        self.assertEqual(
            self.check("constexpr int Size(const QString &text) {\n\treturn text.size();\n}\n"),
            [],
        )

    def test_accepts_if_constexpr(self):
        self.assertEqual(
            self.check("void Go() {\n\tif constexpr (true) {\n\t\treturn;\n\t}\n}\n"),
            [],
        )

    def test_accepts_a_direct_initializer(self):
        self.assertEqual(self.check("constexpr auto kOk(5);\n"), [])

    def test_ignores_a_comment_that_mentions_a_user_literal(self):
        self.assertEqual(
            self.check('// constexpr auto kOk = u"a"_q;\nconstexpr auto kOk = 5;\n'),
            [],
        )


class UnqualifiedNameTest(CxxPitfallsTest):
    MODEL = "Telegram/SourceFiles/serein/filters/model.h"
    DECLARATION = "namespace Serein::Filters {\n[[nodiscard]] int HiddenAuthorSet(int raw);\n}\n"

    def build(self, body):
        self.write(self.MODEL, self.DECLARATION)
        self.write(SOURCE, body)
        return self.warnings()

    def test_warns_on_an_unqualified_call_from_a_sibling_namespace(self):
        found = self.build(
            "namespace Serein::Hooks::Filters {\n"
            "bool HiddenPeer() {\n"
            "\treturn HiddenAuthorSet(1) > 0;\n"
            "}\n"
            "}\n"
        )
        self.assertEqual(len(found), 1, found)
        self.assertIn("Serein::Filters", found[0])

    def test_warns_on_an_unqualified_class_scope_lookup(self):
        self.write(
            self.MODEL,
            "namespace Serein::Filters {\nclass LocalBlocked final {\n};\n}\n",
        )
        self.write(
            SOURCE,
            "namespace Serein::Hooks::Filters {\n"
            "bool HiddenPeer() {\n"
            "\treturn LocalBlocked::For();\n"
            "}\n"
            "}\n",
        )
        found = self.warnings()
        self.assertEqual(len(found), 1, found)

    def test_accepts_a_using_directive(self):
        self.assertEqual(
            self.build(
                "namespace Serein::Hooks::Filters {\n"
                "using namespace Serein::Filters;\n"
                "bool HiddenPeer() {\n"
                "\treturn HiddenAuthorSet(1) > 0;\n"
                "}\n"
                "}\n"
            ),
            [],
        )

    def test_accepts_a_using_declaration(self):
        self.assertEqual(
            self.build(
                "namespace Serein::Hooks::Filters {\n"
                "using Serein::Filters::HiddenAuthorSet;\n"
                "bool HiddenPeer() {\n"
                "\treturn HiddenAuthorSet(1) > 0;\n"
                "}\n"
                "}\n"
            ),
            [],
        )

    def test_accepts_a_qualified_call(self):
        self.assertEqual(
            self.build(
                "namespace Serein::Hooks::Filters {\n"
                "bool HiddenPeer() {\n"
                "\treturn Serein::Filters::HiddenAuthorSet(1) > 0;\n"
                "}\n"
                "}\n"
            ),
            [],
        )

    def test_accepts_a_call_from_the_declaring_namespace(self):
        self.assertEqual(
            self.build(
                "namespace Serein::Filters {\n"
                "bool HiddenPeer() {\n"
                "\treturn HiddenAuthorSet(1) > 0;\n"
                "}\n"
                "}\n"
            ),
            [],
        )

    def test_accepts_a_call_from_an_enclosing_namespace(self):
        self.assertEqual(
            self.build(
                "namespace Serein {\n"
                "bool HiddenPeer() {\n"
                "\treturn Filters::HiddenAuthorSet(1) > 0;\n"
                "}\n"
                "}\n"
            ),
            [],
        )

    def test_accepts_a_name_the_file_declares_itself(self):
        self.assertEqual(
            self.build(
                "namespace Serein::Hooks::Filters {\n"
                "int HiddenAuthorSet(int raw);\n"
                "bool HiddenPeer() {\n"
                "\treturn HiddenAuthorSet(1) > 0;\n"
                "}\n"
                "}\n"
            ),
            [],
        )

    def test_accepts_a_global_name_with_the_same_spelling(self):
        self.write("Telegram/SourceFiles/data/data_peer.h", "int HiddenAuthorSet(int raw);\n")
        self.write(self.MODEL, self.DECLARATION)
        self.write(
            SOURCE,
            "namespace Serein::Hooks::Filters {\n"
            "bool HiddenPeer() {\n"
            "\treturn HiddenAuthorSet(1) > 0;\n"
            "}\n"
            "}\n",
        )
        self.assertEqual(self.warnings(), [])

    def test_accepts_a_use_inside_a_class_body(self):
        self.assertEqual(
            self.build(
                "namespace Serein::Hooks::Filters {\n"
                "class Hook final {\n"
                "public:\n"
                "\tbool HiddenPeer() {\n"
                "\t\treturn HiddenAuthorSet(1) > 0;\n"
                "\t}\n"
                "};\n"
                "}\n"
            ),
            [],
        )

    def test_ignores_headers(self):
        self.write(self.MODEL, self.DECLARATION)
        self.write(
            HEADER,
            "namespace Serein::Hooks::Filters {\n"
            "inline bool HiddenPeer() {\n"
            "\treturn HiddenAuthorSet(1) > 0;\n"
            "}\n"
            "}\n",
        )
        self.assertEqual(self.warnings(), [])


class MainTest(CxxPitfallsTest):
    def run_main(self):
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            code = check_cxx_pitfalls.main(["--root", str(self.root)])
        return code, output.getvalue()

    def test_a_clean_tree_is_silent(self):
        self.write(HEADER, "namespace Serein::Filters {\nclass Ok final {\n};\n}\n")
        code, output = self.run_main()
        self.assertEqual(code, 0)
        self.assertEqual(output, "")

    def test_a_violation_fails(self):
        self.write("Telegram/SourceFiles/data/data_peer.h", "class PeerData {\n};\n")
        self.write(HEADER, "namespace Data {\nclass PeerData;\n}\n")
        code, output = self.run_main()
        self.assertEqual(code, 1)
        self.assertIn("PeerData", output)


if __name__ == "__main__":
    unittest.main()
