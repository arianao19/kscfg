// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.h"

#include "line_document.h"

using namespace kinesis;

TEST(line_document_roundtrips_exact_bytes) {
    const std::string cases[] = {
        "",
        "\n",
        "\r\n",
        "a",
        "a\n",
        "a\r\n",
        "a\nb\r\n",
        "\xEF\xBB\xBF[a]>[b]\r\n",
        " one \n\nthree\r\nno-final-newline"
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        LineDocument doc = LineDocument::parse(cases[i]);
        CHECK_EQ_STR(doc.serialize(), cases[i]);
    }
}

TEST(line_document_bom_is_preserved_and_not_in_text) {
    LineDocument doc = LineDocument::parse("\xEF\xBB\xBF<base>\r\n");
    CHECK_EQ_INT(doc.line_count(), 1);
    CHECK_EQ_STR(doc.line(0).text, "<base>");
    CHECK_EQ_STR(doc.bom(), "\xEF\xBB\xBF");
    CHECK_EQ_STR(doc.serialize(), "\xEF\xBB\xBF<base>\r\n");
}

TEST(line_document_dominant_eol_defaults_to_crlf) {
    LineDocument empty = LineDocument::parse("");
    CHECK(empty.dominant_eol() == EOL_CRLF);
    LineDocument mixed = LineDocument::parse("a\r\nb\nc\r\n");
    CHECK(mixed.dominant_eol() == EOL_CRLF);
    LineDocument lf = LineDocument::parse("a\nb\nc\r\n");
    CHECK(lf.dominant_eol() == EOL_LF);
}

TEST(line_document_replace_preserves_original_eol) {
    LineDocument doc = LineDocument::parse("first\r\nsecond\nthird");
    doc.replace_line_text(0, "FIRST");
    doc.replace_line_text(1, "SECOND");
    doc.replace_line_text(2, "THIRD");
    CHECK_EQ_STR(doc.serialize(), "FIRST\r\nSECOND\nTHIRD");
}

TEST(line_document_prepend_preserves_rest) {
    LineDocument doc = LineDocument::parse("[a]>[b]\r\nkeep\n");
    doc.prepend_to_line_text(0, "*");
    CHECK_EQ_STR(doc.serialize(), "*[a]>[b]\r\nkeep\n");
}

TEST(line_document_insert_and_append) {
    LineDocument doc = LineDocument::parse("one\r\ntwo");
    doc.append_line("three");
    CHECK_EQ_STR(doc.serialize(), "one\r\ntwo\r\nthree\r\n");
    doc.insert_line(1, "middle");
    CHECK_EQ_STR(doc.serialize(), "one\r\nmiddle\r\ntwo\r\nthree\r\n");
}

TEST(line_document_lf_file_insert_uses_lf) {
    LineDocument doc = LineDocument::parse("one\ntwo\n");
    doc.append_line("three");
    CHECK_EQ_STR(doc.serialize(), "one\ntwo\nthree\n");
}

TEST(line_document_assign_bytes_resets) {
    LineDocument doc = LineDocument::parse("old\r\n");
    doc.assign_bytes("new\n");
    CHECK_EQ_STR(doc.serialize(), "new\n");
    CHECK(doc.bytes_equal(LineDocument::parse("new\n")));
}
