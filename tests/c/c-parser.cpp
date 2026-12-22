// Copyright (C) 2017 xaizek <xaizek@posteo.net>
//
// This file is part of zograscope.
//
// zograscope is free software: you can redistribute it and/or modify
// it under the terms of version 3 of the GNU Affero General Public License as
// published by the Free Software Foundation.
//
// zograscope is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with zograscope.  If not, see <http://www.gnu.org/licenses/>.

// These are tests of basic properties of a parser.  Things like:
//  - whether some constructs can be parsed
//  - whether elements are identified correctly

#include "Catch/catch.hpp"

#include <boost/algorithm/string/predicate.hpp>

#include <functional>
#include <iostream>

#include "c/C11SType.hpp"
#include "STree.hpp"
#include "TreeBuilder.hpp"
#include "tree.hpp"
#include "types.hpp"

#include "tests.hpp"

static int countNodes(const Node &root);

TEST_CASE("Empty input is OK", "[parser][extensions]")
{
    using namespace c11stypes;

    CHECK(cIsParsed(""));
    CHECK(cIsParsed("      "));
    CHECK(cIsParsed("\t\n \t \n"));

    Tree tree = parseC("");
    CHECK(tree.getRoot()->stype == +C11SType::TranslationUnit);
}

TEST_CASE("Semicolon after function definition", "[parser][extensions]")
{
    CHECK(cIsParsed("void f() {};"));
    CHECK(cIsParsed("void f() {};"));
}

TEST_CASE("Empty top-level statement", "[parser][extensions]")
{
    CHECK(cIsParsed(";"));
    CHECK(cIsParsed(";;"));

    CHECK(cIsParsed(";  void f() {}"));
    CHECK(cIsParsed(";; void f() {}"));
    CHECK(cIsParsed(";; void f() {} ;"));
    CHECK(cIsParsed(";; void f() {} ;;"));
    CHECK(cIsParsed("   void f() {} ;;"));
    CHECK(cIsParsed("   void f() {}  ;"));
}

TEST_CASE("Missing final newline is added", "[parser][extensions]")
{
    Tree tree;

    tree = parseC("\n// Comment");
    CHECK(findNode(tree, Type::Comments, "// Comment") != nullptr);

    // Parsing such line second time messed up state of the lexer and caused
    // attempt to allocate (size_t)-1 bytes.
    tree = parseC("\n// Comment");
    CHECK(findNode(tree, Type::Comments, "// Comment") != nullptr);
}

TEST_CASE("Non-UNIX EOLs are allowed", "[parser]")
{
    CHECK(cIsParsed("int\r\na\r;\n"));
}

TEST_CASE("Error message counts tabulation as single character", "[parser]")
{
    StreamCapture cerrCapture(std::cerr);
    CHECK_FALSE(cIsParsed("\t\x01;"));
    REQUIRE(boost::starts_with(cerrCapture.get(), "<input>:1:2:"));
}

TEST_CASE("Top-level macros are parsed successfully", "[parser][extensions]")
{
    CHECK(cIsParsed("TSTATIC_DEFS(int func(type *var);)"));
    CHECK(cIsParsed("ARRAY_GUARD(sort_enum, 1 + SK_COUNT);"));
    CHECK(cIsParsed("XX(state_t) st;"));
    CHECK(cIsParsed("MACRO();"));
}

TEST_CASE("Empty initializer list is parsed", "[parser][extensions]")
{
    CHECK(cIsParsed("args_t args = {};"));
}

TEST_CASE("Bit field is parsed", "[parser][conflicts]")
{
    CHECK(cIsParsed("struct s { unsigned int stuff : 1; };"));
}

TEST_CASE("Conversion is not ambiguous", "[parser][conflicts]")
{
    CHECK(cIsParsed("void f() { if ((size_t)*nlines == 1); }"));
    CHECK(cIsParsed("int a = (type)&a;"));
    CHECK(cIsParsed("int a = (type)*a;"));
    CHECK(cIsParsed("int a = (type)+a;"));
    CHECK(cIsParsed("int a = (type)-a;"));
    CHECK(cIsParsed("int a = (type)~a;"));
}

TEST_CASE("Postponed nodes aren't lost on conflict resolution via merging",
          "[parser][postponed][conflicts]")
{
    Tree tree = parseC(R"(
        struct s {
            // Comment1
            int b : 1; // Comment2
        };
    )");

    CHECK(findNode(tree, Type::Comments, "// Comment1") != nullptr);
}

TEST_CASE("sizeof() expr is resolved to a builtin type", "[parser][conflicts]")
{
    Tree tree = parseC(R"(
        void f() {
            sizeof(int);
        }
    )");

    CHECK(findNode(tree, Type::Types, "int") != nullptr);
}

TEST_CASE("sizeof() is resolved to expression by default",
          "[parser][conflicts]")
{
    Tree tree = parseC(R"(
        void f() {
            sizeof(var);
        }
    )");

    CHECK(findNode(tree, Type::Identifiers, "var") != nullptr);
}

TEST_CASE("Declaration/statement conflict is resolved as expected",
          "[parser][conflicts]")
{
    Tree tree = parseC(R"(
        void f() {
            stmt;
            userType var;
            func(arg);
        }
    )");

    CHECK(findNode(tree, Type::Identifiers, "stmt") != nullptr);

    CHECK(findNode(tree, Type::UserTypes, "userType") != nullptr);
    CHECK(findNode(tree, Type::Identifiers, "var") != nullptr);

    CHECK(findNode(tree, Type::Functions, "func") != nullptr);
    CHECK(findNode(tree, Type::Identifiers, "arg") != nullptr);
}

TEST_CASE("Multi-line string literals are parsed", "[parser]")
{
    const char *const str = R"(
        const char *str = "\
        ";
    )";

    CHECK(cIsParsed(str));
}

TEST_CASE("Postponed nodes before string literals are preserved",
          "[parser][postponed]")
{
    Tree tree = parseC(R"(
        const char *str = /*str*/ "";
    )");

    CHECK(findNode(tree, Type::Comments, "/*str*/") != nullptr);
}

TEST_CASE("Postponed nodes between string literals are preserved",
          "[parser][postponed]")
{
    Tree tree = parseC(R"(
        const char *str = "" /*str*/ "";
    )");

    CHECK(printSubTree(*tree.getRoot(), true) ==
          "constchar*str=\"\"/*str*/\"\";");
}

TEST_CASE("Escaping of newline isn't rejected", "[parser]")
{
    const char *const str = R"(
        int \
            a;
    )";

    CHECK(cIsParsed(str));
}

TEST_CASE("Macros without args after function declaration are parsed",
          "[parser]")
{
    const char *const str =
        "char * format(const char fmt[], ...) _gnuc_printf;";
    CHECK(cIsParsed(str));
}

TEST_CASE("Macros with args after function declaration are parsed", "[parser]")
{
    const char *const str =
        "char * format(const char fmt[], ...) _gnuc_printf(1, 2);";
    CHECK(cIsParsed(str));
}

TEST_CASE("Function pointers returning user-defined types", "[parser]")
{
    CHECK(cIsParsed("typedef wint_t (*f)(int);"));
}

TEST_CASE("Attributes", "[parser][extensions]")
{
    SECTION("Attributes in typedef") {
        const char *const str =
            "typedef union { int a, b; } __attribute__((packed)) u;";
        CHECK(cIsParsed(str));
    }

    SECTION("Attributes on structs") {
        const char *const str = R"(
            struct bla {
                char field;
            } __attribute__((packed, aligned));

            struct bla {
                char field;
            } __attribute__((packed, aligned(128)));
        )";
        CHECK(cIsParsed(str));
    }

    SECTION("Attributes on functions") {
        const char *const str = R"(
            void format(const char format[], ...)
                 __attribute__((format(printf, 1,2)));
        )";
        CHECK(cIsParsed(str));
    }

    SECTION("Attributes on variables") {
        const char *const str = R"(
            uint8_t some_buf[BUF_SIZE] __attribute__((section(".my_section")));
        )";
        CHECK(cIsParsed(str));
    }
}

TEST_CASE("Extra braces around call", "[parser][conflict]")
{
    CHECK(cIsParsed("int x = (U64)(func(a)) * b;"));
}

TEST_CASE("Types in macro arguments", "[parser][conflict]")
{
    CHECK(cIsParsed("int x = va_arg(ap, int);"));
}

TEST_CASE("Macro definition of function declaration", "[parser]")
{
    CHECK(cIsParsed("int DECL(func, (int arg), stuff);"));
}

TEST_CASE("extern C", "[parser]")
{
    CHECK(cIsParsed(R"(extern "C" { void f(); })"));
    CHECK(cIsParsed(R"(extern "C" { void f(); };)"));
}

TEST_CASE("asm directives", "[parser][extensions]")
{
    SECTION("asm without volatile") {
        const char *const str = R"(
            void f() {
                asm("isync" ::: "memory");
            }
        )";
        CHECK(cIsParsed(str));
    }

    SECTION("asm with volatile") {
        const char *const str = R"(
            void f() {
                asm volatile("isync" ::: "memory");
            }
        )";
        CHECK(cIsParsed(str));
    }

    SECTION("__asm__ without __volatile__") {
        const char *const str = R"(
            void f() {
                __asm__("" ::: "memory");
            }
        )";
        CHECK(cIsParsed(str));
    }

    SECTION("__asm__ with __volatile__") {
        const char *const str = R"(
            void f() {
                __asm__ __volatile__("" ::: "memory");
            }
        )";
        CHECK(cIsParsed(str));
    }

    SECTION("top-level asm directive") {
        const char *const str = R"(
            asm("isync" ::: "memory");
            asm volatile("isync" ::: "memory");
            __asm__("isync" ::: "memory");
            __asm__ __volatile__("isync" ::: "memory");
        )";
        CHECK(cIsParsed(str));
    }

    SECTION("asm for a variable") {
        const char *const str = R"(
            register int r2 __asm__("r2");
            register int r3 asm("r3");
        )";
        CHECK(cIsParsed(str));
    }

    SECTION("complex asm syntax") {
        const char *const str = R"(
            void f() {
                asm volatile("isync" : "+r"(r3) :: "memory");
                asm volatile("isync" : "+r"(r3) :: "r30", "memory");
            }
        )";
        CHECK(cIsParsed(str));
    }

    SECTION("complex expressions") {
        const char *const str = R"(
            asm volatile(
                "inc eax\n"
                :: "r"(function(arg) + 12), "r"(anotherf(more, args, "here"))
                : "memory");
        )";
        CHECK(cIsParsed(str));
    }
}

TEST_CASE("Trailing id in bitfield declarator is variable by default",
          "[parser][conflicts]")
{
    Tree tree = parseC("struct s { int b : 1; };");
    CHECK(findNode(tree, Type::Identifiers, "b") != nullptr);
}

TEST_CASE("Single comment adds just one node to the tree",
          "[parser][postponed]")
{
    Tree withoutComment = parseC(R"(
        void f()
        {
        }
    )");
    Tree withComment = parseC(R"(
        // Comment
        void f()
        {
        }
    )");
    CHECK(countNodes(*withComment.getRoot()) ==
          countNodes(*withoutComment.getRoot()) + 2);
}

TEST_CASE("Floating point suffix isn't parsed standalone", "[parser]")
{
    CHECK(cIsParsed("float a = p+0;"));
    CHECK(cIsParsed("float a = p+0.5;"));
    CHECK(cIsParsed("double a = p+0;"));
    CHECK(cIsParsed("double a = p-0.1;"));
}

TEST_CASE("All forms of struct/union declarations are recognized", "[parser]")
{
    CHECK(cIsParsed("struct { };"));
    CHECK(cIsParsed("struct name { };"));
    CHECK(cIsParsed("struct name;"));
    CHECK(cIsParsed("union { };"));
    CHECK(cIsParsed("union name { };"));
    CHECK(cIsParsed("union name;"));
}

TEST_CASE("Parameter declaration can be followed by a macro",
          "[parser][extensions]")
{
    CHECK(cIsParsed("void f(char *name attr);"));
}

TEST_CASE("Function pointer can have its type modifiers",
          "[parser][conflicts][extensions]")
{
    CHECK(cIsParsed("int a = (LONG (WINAPI *)(HKEY))GPA();"));
    CHECK(cIsParsed("void (_cdecl *fptr)();"));
}

TEST_CASE("Single argument in parameter list is recognized as type",
          "[parser][conflicts][extensions]")
{
    // This should be a macro, because parameters must be named, but that's not
    // that important.
    Tree tree = parseC("void f(C) { }");
    CHECK(findNode(tree, Type::Functions, "f") != nullptr);
    CHECK(findNode(tree, Type::UserTypes, "C") != nullptr);
}

TEST_CASE("Single argument function declarations", "[parser][extensions]")
{
    Tree tree;

    tree = parseC("void func(type **arg);");
    CHECK(findNode(tree, Type::Functions, "func") != nullptr);
    CHECK(findNode(tree, Type::UserTypes, "type") != nullptr);
    CHECK(findNode(tree, Type::Identifiers, "arg") != nullptr);

    tree = parseC("void func(const type *arg UNUSED);");
    CHECK(findNode(tree, Type::Functions, "func") != nullptr);
    CHECK(findNode(tree, Type::UserTypes, "type") != nullptr);
    CHECK(findNode(tree, Type::Identifiers, "arg") != nullptr);
    CHECK(findNode(tree, Type::Identifiers, "UNUSED") != nullptr);
}

TEST_CASE("Function name token is identified when followed with whitespace",
          "[parser]")
{
    Tree tree;

    tree = parseC("void f();");
    CHECK(findNode(tree, Type::Functions, "f") != nullptr);

    tree = parseC("void f ();");
    CHECK(findNode(tree, Type::Functions, "f") != nullptr);

    tree = parseC("void f\n();");
    CHECK(findNode(tree, Type::Functions, "f") != nullptr);
}

TEST_CASE("Control-flow macros are allowed", "[parser][extensions]")
{
    const char *const str = R"(
        int f() {
            MACRO(arg) {
            }

            MACRO(arg)
                if (cond) action;

            switch (c){
                case 'P':
                    MACRO(arg)
                        if (cond)
                            break;
            }

            if (cond)
                MACRO(arg)
                    stmt;
        }
    )";

    CHECK(cIsParsed(str));
}

TEST_CASE("Comments don't affect resolution of declaration/statement conflict",
          "[parser][postponed][conflicts]")
{
    Tree tree;

    tree = parseC("void f() { thisIsStatement; }");
    CHECK(findNode(tree, Type::Identifiers, "thisIsStatement") != nullptr);

    tree = parseC("void f() { /* comment */ thisIsStatement; }");
    CHECK(findNode(tree, Type::Identifiers, "thisIsStatement") != nullptr);

    tree = parseC(R"(
        void f() {
        #include "file.h"
            thisIsStatement;
        })"
    );
    CHECK(findNode(tree, Type::Identifiers, "thisIsStatement") != nullptr);
}

TEST_CASE("Single-parameter macro at global scope",
          "[parser][conflicts][extensions]")
{
    Tree tree = parseC("DECLARE(rename_inside_subdir_ok);");
    CHECK(findNode(tree, Type::Functions, "DECLARE") != nullptr);
}

TEST_CASE("Multiple type specifiers inside structures", "[parser]")
{
    Tree tree = parseC("struct name { unsigned int field; };", true);
    CHECK(findNode(tree, Type::Virtual, "unsignedintfield;") != nullptr);
}

TEST_CASE("Declaration in for loop with typedef is not ambiguous",
          "[parser][conflicts]")
{
    Tree tree;

    tree = parseC("void f() { for (size_t i = 0; ;) { } }");
    CHECK(findNode(tree, Type::UserTypes, "size_t") != nullptr);

    tree = parseC("void f() { for (size_t i = 0; i < 10;) { } }");
    CHECK(findNode(tree, Type::UserTypes, "size_t") != nullptr);

    tree = parseC("void f() { for (size_t i = 0; ; ++i) { } }");
    CHECK(findNode(tree, Type::UserTypes, "size_t") != nullptr);

    tree = parseC("void f() { for (size_t i = 0; i < 10; ++i) { } }");
    CHECK(findNode(tree, Type::UserTypes, "size_t") != nullptr);
}

TEST_CASE("EOL continuation is identified in C", "[parser]")
{
    Tree tree = parseC(R"(
        int a \
        ;
    )");
    const Node *node = findNode(tree, [](const Node *node) {
                                    return node->label == "\\";
                                });
    REQUIRE(node != nullptr);
    CHECK(tree.getLanguage()->isEolContinuation(node));
}

TEST_CASE("Tabulation of size 1 is allowed", "[parser]")
{
    int tabWidth = 1;

    const char *const str = ""
        "// 0\n"
        "\t// 1\n"
        "\t\t// 2\n"
    ;

    cpp17::pmr::monolithic mr;
    std::unique_ptr<Language> lang = Language::create("file.c");

    TreeBuilder tb = lang->parse(str, "<input>", tabWidth, /*debug=*/false, mr);
    REQUIRE_FALSE(tb.hasFailed());

    STree stree(std::move(tb), str, false, false, *lang, mr);
    Tree tree(std::move(lang), tabWidth, str, stree.getRoot());

    const Node *node;

    node = findNode(tree, Type::Comments, "// 0");
    REQUIRE(node);
    CHECK(node->col == 1);

    node = findNode(tree, Type::Comments, "// 1");
    REQUIRE(node);
    CHECK(node->col == 2);

    node = findNode(tree, Type::Comments, "// 2");
    REQUIRE(node);
    CHECK(node->col == 3);
}

TEST_CASE("Memory not exhausted", "[parser]")
{
    const char *const str = R"(
        void f() {
            for (uint8_t i = 0; i < MAX_I; i++) {
                for (int j = 0; j < MAX_J; j++) {
                    uint32_t mask = MASK(i, 123, 11) | MASK(j, 117, 15);
                    uint32_t val1 = (0xfa << 12) | (mask & ~0xf);
                    uint32_t val2 = (0x00 << 12) | (mask & ~0xf);
                    char path_1[24], path_2[24];
                    snprintf(path_1, sizeof(path_1), "/some/dir%d/%d", 2, val1);
                    snprintf(path_2, sizeof(path_2), "/some/dir%d/%d", 3, val2);

                    if (!node->id) {
                        process_it(tree, node, val2);
                        process_it(tree, l2_node, val1, node->id);
                    }

                    fill_cpu_node(tree, cpu_node, i, pir, l2_node->id);
                }
            }
        }
    )";

    CHECK(cIsParsed(str));
}

TEST_CASE("Static assert is parsed", "[parser]")
{
    CHECK(cIsParsed(R"(_Static_assert(2 + 2 == 4, "All is lost...");)"));
}

TEST_CASE("Message in static assert is optional", "[parser][extensions]")
{
    // An extension in C11 (in standard since C23).
    CHECK(cIsParsed(R"(_Static_assert(2 + 2 == 4);)"));
}

TEST_CASE("Compound literal is parsed", "[parser]")
{
    CHECK(cIsParsed("struct s v = (struct s){ 0 };"));
    CHECK(cIsParsed("struct s v = (struct s){ .field = value };"));
    CHECK(cIsParsed("struct s v = (struct s){ .f1 = 1, .f2 = 2, };"));
}

TEST_CASE("Compound literal with an empty initalizer", "[parser][extensions]")
{
    // A GNU extension.
    CHECK(cIsParsed("struct s v = (struct s){ };"));
}

static int
countNodes(const Node &root)
{
    int count = 0;

    std::function<void(const Node &)> visit = [&](const Node &node) {
        if (node.next != nullptr) {
            return visit(*node.next);
        }

        ++count;

        for (const Node *child : node.children) {
            visit(*child);
        }
    };

    visit(root);
    return count;
}
