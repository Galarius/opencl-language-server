//
//  spec-tests.cpp
//  opencl-language-server-tests
//

#include "spec.hpp"
#include "symbol.hpp"
#include "translation.hpp"
#include "utils.hpp"

#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <set>
#include <string>
#include <utility>

using namespace ocls;

namespace {

bool Contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

// Whether markdown of the table reads so
bool Says(std::string_view markdown, std::string_view part)
{
    return Contains(utils::WithoutMarkdown(std::string(markdown)), part);
}

// Extensions of vendors are not a part of the specification
bool IsOfVendor(const std::string &name)
{
    return name.rfind("intel_", 0) == 0 || name.rfind("amd_", 0) == 0 || name.rfind("arm_", 0) == 0;
}

struct Coverage
{
    size_t visited = 0;
    std::set<std::string> missing;
};

CXChildVisitResult visitForMissing(CXCursor cursor, CXCursor /*parent*/, CXClientData clientData)
{
    if (clang_getCursorKind(cursor) == CXCursor_FunctionDecl && IsBuiltin(cursor))
    {
        const auto name = ToString(clang_getCursorSpelling(cursor));
        const bool isInternal = name.rfind("__", 0) == 0;
        auto *coverage = static_cast<Coverage *>(clientData);
        ++coverage->visited;
        if (!isInternal && !IsOfVendor(name) && !FindSpecEntry(name))
        {
            coverage->missing.insert(name);
        }
    }
    return CXChildVisit_Continue;
}

} // namespace

// A new release of the specification may be laid out differently
TEST(SpecTest, EveryBuiltinOfTheHeaders_shouldHaveAnEntry)
{
    const auto file = (std::filesystem::temp_directory_path() / "ocls-spec-test.cl").string();
    std::ofstream(file) << "";
    auto store = CreateTranslationUnitStore();
    store->SaveHeaders();

    Coverage coverage;
    for (const char *standard : {"CL1.2", "CL2.0", "CL3.0"})
    {
        const auto options = BuildDefaultTranslationOptions(standard);
        store->SetTranslationOptions({options, options});
        store->OnFileOpen(file, "");
        CXTranslationUnit tu = store->GetTranslationUnit(file);
        ASSERT_NE(tu, nullptr);
        clang_visitChildren(clang_getTranslationUnitCursor(tu), visitForMissing, &coverage);
        store->OnFileClose(file);
    }
    std::filesystem::remove(file);

    // Thousands, if the headers are read
    EXPECT_GT(coverage.visited, 1000u);
    EXPECT_EQ(coverage.missing, std::set<std::string> {});
}

TEST(SpecTest, WrappedPrototype_shouldBeOnOneLine)
{
    const auto *entry = FindSpecEntry("barrier");

    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->prototypes.substr(0, entry->prototypes.find('\n')), "void barrier(cl_mem_fence_flags flags)");
}

// The specification lists pseudo code and macros as it lists prototypes
TEST(SpecTest, CodeThatIsNotAPrototype_shouldNotBeTakenForOne)
{
    for (const char *name : {"if", "frac", "address_mode", "INT_MIN"})
    {
        EXPECT_EQ(FindSpecEntry(name), nullptr) << name;
    }
    const auto *entry = FindSpecEntry("fabs");
    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->prototypes, "gentype fabs(gentype)");
    EXPECT_NE(FindSpecEntry("ATOMIC_VAR_INIT"), nullptr);
}

TEST(SpecTest, Description_shouldKeepCodeListsAndTables)
{
    const std::pair<const char *, const char *> parts[] = {
        {"atomic_compare_exchange_strong", "if (memcmp(object, expected"},
        {"atomic_work_item_fence", "- is an acquire fence"},
        {"atomic_fetch_add", "xor | ^ | bitwise exclusive or"},
        {"convert_int", "convert_destType(sourceType)"},
        {"expm1", "e^x - 1.0"}};
    for (const auto &[name, part] : parts)
    {
        const auto *entry = FindSpecEntry(name);
        ASSERT_NE(entry, nullptr) << name;
        EXPECT_TRUE(Says(entry->description, part)) << name << ": " << part;
    }
}

TEST(SpecTest, Placeholders_shouldBeReplacedInPrototypes)
{
    for (const char *name : {"atomic_fetch_add", "work_group_reduce_add", "sub_group_scan_inclusive_max"})
    {
        const auto *entry = FindSpecEntry(name);
        ASSERT_NE(entry, nullptr) << name;
        EXPECT_TRUE(Contains(entry->prototypes, std::string(name) + "(") ||
                    Contains(entry->prototypes, std::string(name) + " (")) << name;
    }
}

TEST(SpecTest, Formulas_shouldKeepTheirParenthesesAndSubscripts)
{
    const auto *copy = FindSpecEntry("async_work_group_copy_3D3D");
    ASSERT_NE(copy, nullptr);
    EXPECT_TRUE(Says(copy->description, "((num_elements_per_line * num_lines) * num_planes)"));

    const auto *linearId = FindSpecEntry("get_global_linear_id");
    ASSERT_NE(linearId, nullptr);
    EXPECT_TRUE(Says(linearId->description, "((get_global_id(2) - get_global_offset(2))"));
    EXPECT_FALSE(Says(linearId->description, "&#"));

    const auto *logarithm = FindSpecEntry("log1p");
    ASSERT_NE(logarithm, nullptr);
    EXPECT_TRUE(Says(logarithm->description, "log_e(1.0 + x)"));
}

TEST(SpecTest, MergedEntry_shouldNotRepeatItself)
{
    for (const char *name : {"read_imagef", "write_imagef", "clamp", "get_image_channel_data_type"})
    {
        const auto *entry = FindSpecEntry(name);
        ASSERT_NE(entry, nullptr) << name;
        for (const auto text : {entry->prototypes, entry->description})
        {
            std::set<std::string> seen;
            std::istringstream lines {std::string(text)};
            std::string line;
            while (std::getline(lines, line))
            {
                // Long ones are sentences of their own
                if (line.size() > 40 && line.rfind("//", 0) != 0)
                {
                    EXPECT_TRUE(seen.insert(line).second) << name << ": " << line;
                }
            }
        }
    }
}

TEST(SpecTest, FunctionsOfAReferencePage_shouldShareItsNotes)
{
    const auto *fma = FindSpecEntry("fma");
    const auto *cosine = FindSpecEntry("cos");

    ASSERT_NE(fma, nullptr);
    ASSERT_NE(cosine, nullptr);
    EXPECT_TRUE(Says(fma->notes, "The generic type name gentype indicates"));
    EXPECT_FALSE(Says(fma->notes, "Returns the correctly rounded"));
    // Stored once
    EXPECT_EQ(fma->notes.data(), cosine->notes.data());

    // Pages name some families, such as "vloadn"
    for (const char *name : {"vload4", "vstorea_half16_rte", "work_group_reduce_add"})
    {
        const auto *member = FindSpecEntry(name);
        ASSERT_NE(member, nullptr) << name;
        EXPECT_FALSE(member->notes.empty()) << name;
    }
}

TEST(SpecTest, Notes_shouldBeThoseOfTheFunctionsTable)
{
    const auto notes = [](const char *name) {
        const auto *entry = FindSpecEntry(name);
        return entry ? std::string(entry->notes) : std::string();
    };

    // Functions that the pages do not name
    EXPECT_TRUE(Says(notes("clamp"), "gentype"));
    EXPECT_TRUE(Says(notes("printf"), "printf"));
    // About the functions of another table
    EXPECT_FALSE(Says(notes("get_global_id"), "cl_khr_subgroups"));
    // A page whose list of names is wrong
    EXPECT_FALSE(Says(notes("work_group_reduce_add"), "uniform_arithmetic"));
    EXPECT_TRUE(Says(notes("work_group_reduce_mul"), "uniform_arithmetic"));
    // Sentences that are the same for every type
    EXPECT_TRUE(Says(
        notes("fma"),
        "gentypef indicates that the function can take any of\n\n"
        "- float, float2, float3, float4, float8, or float16\n\n"
        "as the type for the arguments."));
}

TEST(SpecTest, Prototypes_shouldBeOnlyThoseOfTheFunction)
{
    for (const char *name : {"write_imagef", "fmin", "vload4", "atom_add", "work_group_commit_read_pipe", "mem_fence"})
    {
        const auto *entry = FindSpecEntry(name);
        ASSERT_NE(entry, nullptr) << name;
        std::istringstream lines {std::string(entry->prototypes)};
        std::string line;
        std::set<std::string> seen;
        while (std::getline(lines, line))
        {
            if (line.rfind("//", 0) == 0)
            {
                continue;
            }
            EXPECT_TRUE(Contains(line, std::string(name) + "(")) << name << ": " << line;
            // Neither two on a line nor an explanation of one
            EXPECT_FALSE(Contains(line, ") void") || Contains(line, "//")) << name << ": " << line;
        }
    }
}

TEST(SpecTest, Notes_shouldNotAnnounceATableThatIsLeftOut)
{
    const auto *workItem = FindSpecEntry("get_global_id");
    const auto *subGroup = FindSpecEntry("get_sub_group_size");
    const auto *math = FindSpecEntry("fma");

    ASSERT_TRUE(workItem && subGroup && math);
    EXPECT_EQ(workItem->notes, "");
    EXPECT_FALSE(Says(math->notes, "table describes the list"));
    // A rule that mentions the table stays
    EXPECT_TRUE(Says(subGroup->notes, "requires support for the cl_khr_subgroups"));
    EXPECT_FALSE(Says(subGroup->notes, "The following table describes the list"));
}

TEST(SpecTest, TablesWithBoldHeadings_shouldBeRead)
{
    const auto *entry = FindSpecEntry("atom_add");

    ASSERT_NE(entry, nullptr);
    EXPECT_TRUE(Contains(entry->prototypes, "int atom_add(volatile __global int *p, int val)"));
    EXPECT_TRUE(Contains(entry->prototypes, "long atom_add(volatile __global long *p, long val)"));
    EXPECT_TRUE(Says(entry->description, "Read the 64-bit value"));
}

TEST(SpecTest, PlusAtTheEndOfALine_shouldStayInAFormula)
{
    const auto *entry = FindSpecEntry("async_work_group_copy_3D3D");

    ASSERT_NE(entry, nullptr);
    EXPECT_TRUE(Says(entry->description, "from (src + (src_offset * num_bytes_per_element))"));
}

TEST(SpecTest, FunctionOfATable_shouldHaveItsPrototypeAndDescription)
{
    const auto *entry = FindSpecEntry("get_global_id");

    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(entry->prototypes, "size_t get_global_id(uint dimindx)");
    EXPECT_TRUE(Says(entry->description, "unique global work-item ID"));
    EXPECT_EQ(entry->anchor, "work-item-functions");
}

// The layouts that the specification has
TEST(SpecTest, FunctionsOfEveryLayout_shouldBeFound)
{
    for (const char *name :
         {"fma",                 // a row of a table
          "read_imagef",         // several tables
          "vload4",              // a name for every vector size
          "work_group_reduce_min", // a name for every operation
          "atomic_fetch_xor_explicit", // code followed by text
          "sub_group_elect",     // code in a table, of an extension
          "read_imageh"})        // text of an extension
    {
        const auto *entry = FindSpecEntry(name);
        ASSERT_NE(entry, nullptr) << name;
        EXPECT_FALSE(entry->prototypes.empty()) << name;
        EXPECT_FALSE(entry->description.empty()) << name;
    }
}

TEST(SpecTest, Conversions_shouldShareTheEntryOfTheirFamily)
{
    ASSERT_NE(FindSpecEntry("convert_float4_sat_rte"), nullptr);
    EXPECT_EQ(FindSpecEntry("convert_float4_sat_rte"), FindSpecEntry("convert_int"));
    ASSERT_NE(FindSpecEntry("as_uint4"), nullptr);
}

TEST(SpecTest, UnknownName_shouldHaveNoEntry)
{
    EXPECT_EQ(FindSpecEntry("increment"), nullptr);
    EXPECT_EQ(FindSpecEntry(""), nullptr);
    EXPECT_EQ(FindSpecEntry("zzz"), nullptr);
}

TEST(SpecTest, Text_shouldHaveNoMarkupLeft)
{
    for (const char *name : {"get_global_id", "vload4", "async_work_group_copy", "atomic_store"})
    {
        const auto *entry = FindSpecEntry(name);
        ASSERT_NE(entry, nullptr) << name;
        const std::string description {entry->description};
        const std::string text = std::string(entry->prototypes) + utils::WithoutMarkdown(description);
        for (const char *markup : {"<strong>", "<em>", "<code>", "{global}", "{opencl_c", "&lt;", "&#"})
        {
            EXPECT_FALSE(Contains(text, markup)) << name << " " << markup;
        }
    }
}

TEST(SpecTest, Text_shouldKeepItsFormatting)
{
    const auto *fma = FindSpecEntry("fma");
    const auto *atomic = FindSpecEntry("atomic_fetch_add");
    const auto *reinterpreting = FindSpecEntry("as_type");

    ASSERT_TRUE(fma && atomic && reinterpreting);
    EXPECT_TRUE(Contains(fma->description, "the sum of *c* with"));
    EXPECT_TRUE(Contains(atomic->description, "| **key** | **op** | **computation** |\n| --- | --- | --- |\n"));
    // The bar of a cell must not end it
    EXPECT_TRUE(Contains(atomic->description, "| `or` | **\\|** |"));
    // Identifiers are not emphasis, but within code nothing is escaped
    EXPECT_TRUE(Contains(atomic->description, "`atomic_intptr_t`"));
    EXPECT_TRUE(Contains(atomic->description, "**atomic\\_fetch**"));
    EXPECT_TRUE(Contains(reinterpreting->description, "```opencl\n"));
}

TEST(WithoutMarkdownTest, shouldLeaveWhatIsWritten)
{
    const std::string markdown = "*a* \\* **b\\_c** and `d*e_f`\n"
                                 "| `or` | **\\|** |\n"
                                 "| --- | --- |\n"
                                 "```opencl\n"
                                 "x = *p | \\n;\n"
                                 "```";

    EXPECT_EQ(utils::WithoutMarkdown(markdown), "a * b_c and d*e_f\nor | |\nx = *p | \\n;");
}
