// Tests for postprocessor/modify_chapters.py.
// Python oracle: test/test_postprocessors.py::TestModifyChaptersPP,
// translated case by case (chapter/sponsor builders, the arrange
// tests, _make_concat_opts + _concat_spec, _quote_for_ffmpeg).
#include "test_common.hpp"

#include <filesystem>
#include <fstream>
#include <map>

#include "pp_modify_chapters.hpp"
#include "pp_sponsorblock.hpp"

using namespace ytdlp;

namespace {

std::string cat_title(const std::string& cat) {
    for (const auto& kv : SponsorBlockPP::categories()) {
        if (kv.first == cat) return kv.second;
    }
    return cat;
}

Value sponsor_chapter(double start, double end, const std::string& cat, bool remove = false,
                      const std::string& title = "") {
    std::string t = title.empty() ? cat_title(cat) : title;
    Value c = Value::object({
        {"start_time", Value(start)},
        {"end_time", Value(end)},
        {"_categories",
         Value::array({Value::array(
             {Value(cat), Value(start), Value(end), Value(t)})})},
    });
    if (remove) c.set("remove", Value(true));
    return c;
}

Value chapter(double start, double end, const std::string& title = "", bool remove = false) {
    Value c = Value::object({
        {"start_time", Value(start)},
        {"end_time", Value(end)},
    });
    if (!title.empty()) c.set("title", Value(title));
    if (remove) c.set("remove", Value(true));
    return c;
}

std::vector<Value> chapters_from_ends(const std::vector<double>& ends,
                                      const std::vector<std::string>& titles) {
    std::vector<Value> out;
    double start = 0;
    for (size_t i = 0; i < ends.size(); ++i) {
        out.push_back(chapter(start, ends[i], titles[i]));
        start = ends[i];
    }
    return out;
}

std::string simple_title(Value v) {
    return std::to_string(v.get_number("start_time")) + "-" +
           std::to_string(v.get_number("end_time")) + "-" + v.get_string("title");
}

// Fake evaluate_outtmpl for sponsor titles: %(key)s and %(key)l
// (list joined with ", ").
std::string fake_evaluate(const std::string& tmpl, const Value& info) {
    std::string out;
    for (size_t i = 0; i < tmpl.size();) {
        if (tmpl[i] == '%' && i + 1 < tmpl.size() && tmpl[i + 1] == '(') {
            size_t close = tmpl.find(')', i + 2);
            if (close != std::string::npos && close + 1 < tmpl.size()) {
                std::string key = tmpl.substr(i + 2, close - (i + 2));
                char conv = tmpl[close + 1];
                const Value* v = info.find(key);
                if (conv == 'l' && v && v->is_array()) {
                    bool first = true;
                    for (const auto& item : v->as_array()) {
                        if (!first) out += ", ";
                        first = false;
                        if (item.is_string()) out += item.as_string();
                    }
                } else if (v && v->is_string()) {
                    out += v->as_string();
                }
                i = close + 2;
                continue;
            }
        }
        out += tmpl[i++];
    }
    return out;
}


int g_case = 0;
void check_arrange(ModifyChaptersPP& pp, std::vector<Value> chapters,
                   const std::vector<Value>& expected_chapters,
                   const std::vector<Value>& expected_removed) {
    ++g_case;
    auto [actual_chapters, actual_removed] = pp.remove_marked_arrange_sponsors(chapters);
    for (auto& c : actual_removed) {
        c.erase("title");
        c.erase("_categories");
    }
    std::vector<Value> expected_removed_clean = expected_removed;
    for (auto& c : expected_removed_clean) {
        c.erase("title");
        c.erase("_categories");
    }
    std::vector<std::string> actual_simple, expected_simple;
    for (const auto& c : actual_chapters) actual_simple.push_back(simple_title(c));
    for (const auto& c : expected_chapters) expected_simple.push_back(simple_title(c));
    if (actual_simple != expected_simple) {
        std::printf("CASE %d chapters mismatch:\n  actual:", g_case);
        for (const auto& t : actual_simple) std::printf(" [%s]", t.c_str());
        std::printf("\n  expected:");
        for (const auto& t : expected_simple) std::printf(" [%s]", t.c_str());
        std::printf("\n");
    }
    CHECK(actual_simple == expected_simple);
    CHECK_EQ(actual_removed.size(), expected_removed_clean.size());
    if (actual_removed.size() == expected_removed_clean.size()) {
        for (size_t i = 0; i < actual_removed.size(); ++i) {
            if (actual_removed[i] != expected_removed_clean[i]) {
                std::printf("CASE %d removed[%zu] mismatch:\n  actual: %s\n  expected: %s\n",
                            g_case, i, actual_removed[i].dump().c_str(),
                            expected_removed_clean[i].dump().c_str());
            }
            CHECK(actual_removed[i] == expected_removed_clean[i]);
        }
    }
}

}  // namespace

int main() {
    PpYdl ydl;
    ydl.evaluate_outtmpl = fake_evaluate;
    ModifyChaptersPP pp(&ydl);

    // CanGetThroughUnaltered
    check_arrange(pp, chapters_from_ends({10, 20, 30, 40}, {"c1", "c2", "c3", "c4"}),
                  chapters_from_ends({10, 20, 30, 40}, {"c1", "c2", "c3", "c4"}), {});

    // ChapterWithSponsors
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({70}, {"c"});
                      v.push_back(sponsor_chapter(10, 20, "sponsor"));
                      v.push_back(sponsor_chapter(30, 40, "preview"));
                      v.push_back(sponsor_chapter(50, 60, "filler"));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 30, 40, 50, 60, 70},
                                     {"c", "[SponsorBlock]: Sponsor", "c",
                                      "[SponsorBlock]: Preview/Recap", "c",
                                      "[SponsorBlock]: Filler Tangent", "c"}),
                  {});

    // SponsorBlockChapters
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({70}, {"c"});
                      v.push_back(sponsor_chapter(10, 20, "chapter", false, "sb c1"));
                      v.push_back(sponsor_chapter(15, 16, "chapter", false, "sb c2"));
                      v.push_back(sponsor_chapter(30, 40, "preview"));
                      v.push_back(sponsor_chapter(50, 60, "filler"));
                      return v;
                  }(),
                  chapters_from_ends({10, 15, 16, 20, 30, 40, 50, 60, 70},
                                     {"c", "[SponsorBlock]: sb c1",
                                      "[SponsorBlock]: sb c1, sb c2",
                                      "[SponsorBlock]: sb c1", "c",
                                      "[SponsorBlock]: Preview/Recap", "c",
                                      "[SponsorBlock]: Filler Tangent", "c"}),
                  {});

    // UniqueNamesForOverlappingSponsors
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({120}, {"c"});
                      v.push_back(sponsor_chapter(10, 45, "sponsor"));
                      v.push_back(sponsor_chapter(20, 40, "selfpromo"));
                      v.push_back(sponsor_chapter(50, 70, "sponsor"));
                      v.push_back(sponsor_chapter(60, 85, "selfpromo"));
                      v.push_back(sponsor_chapter(90, 120, "selfpromo"));
                      v.push_back(sponsor_chapter(100, 110, "sponsor"));
                      return v;
                  }(),
                  chapters_from_ends(
                      {10, 20, 40, 45, 50, 60, 70, 85, 90, 100, 110, 120},
                      {"c", "[SponsorBlock]: Sponsor",
                       "[SponsorBlock]: Sponsor, Unpaid/Self Promotion",
                       "[SponsorBlock]: Sponsor", "c", "[SponsorBlock]: Sponsor",
                       "[SponsorBlock]: Sponsor, Unpaid/Self Promotion",
                       "[SponsorBlock]: Unpaid/Self Promotion", "c",
                       "[SponsorBlock]: Unpaid/Self Promotion",
                       "[SponsorBlock]: Unpaid/Self Promotion, Sponsor",
                       "[SponsorBlock]: Unpaid/Self Promotion"}),
                  {});

    // ChapterWithCuts
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({70}, {"c"});
                      v.push_back(chapter(10, 20, "", true));
                      v.push_back(sponsor_chapter(30, 40, "sponsor", true));
                      v.push_back(chapter(50, 60, "", true));
                      return v;
                  }(),
                  chapters_from_ends({40}, {"c"}),
                  {chapter(10, 20, "", true), chapter(30, 40, "", true),
                   chapter(50, 60, "", true)});

    // ChapterWithSponsorsAndCuts
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({70}, {"c"});
                      v.push_back(sponsor_chapter(10, 20, "sponsor"));
                      v.push_back(sponsor_chapter(30, 40, "selfpromo", true));
                      v.push_back(sponsor_chapter(50, 60, "interaction"));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 40, 50, 60},
                                     {"c", "[SponsorBlock]: Sponsor", "c",
                                      "[SponsorBlock]: Interaction Reminder", "c"}),
                  {chapter(30, 40, "", true)});

    // ChapterWithSponsorCutInTheMiddle
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({70}, {"c"});
                      v.push_back(sponsor_chapter(10, 60, "sponsor"));
                      v.push_back(sponsor_chapter(20, 30, "selfpromo", true));
                      v.push_back(chapter(40, 50, "", true));
                      return v;
                  }(),
                  chapters_from_ends({10, 40, 50},
                                     {"c", "[SponsorBlock]: Sponsor", "c"}),
                  {sponsor_chapter(20, 30, "selfpromo", true),
                   chapter(40, 50, "", true)});

    // ChapterWithCutHidingSponsor
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({60}, {"c"});
                      v.push_back(sponsor_chapter(10, 20, "intro"));
                      v.push_back(sponsor_chapter(30, 40, "sponsor"));
                      v.push_back(sponsor_chapter(50, 60, "outro"));
                      v.push_back(sponsor_chapter(20, 50, "selfpromo", true));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 30},
                                     {"c", "[SponsorBlock]: Intermission/Intro Animation",
                                      "[SponsorBlock]: Endcards/Credits"}),
                  {sponsor_chapter(20, 50, "selfpromo", true)});

    // ChapterWithAdjacentSponsors
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({70}, {"c"});
                      v.push_back(sponsor_chapter(10, 20, "sponsor"));
                      v.push_back(sponsor_chapter(20, 30, "selfpromo"));
                      v.push_back(sponsor_chapter(30, 40, "interaction"));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 30, 40, 70},
                                     {"c", "[SponsorBlock]: Sponsor",
                                      "[SponsorBlock]: Unpaid/Self Promotion",
                                      "[SponsorBlock]: Interaction Reminder", "c"}),
                  {});

    // ChapterWithAdjacentCuts
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({70}, {"c"});
                      v.push_back(sponsor_chapter(10, 20, "sponsor"));
                      v.push_back(sponsor_chapter(20, 30, "interaction", true));
                      v.push_back(chapter(30, 40, "", true));
                      v.push_back(sponsor_chapter(40, 50, "selfpromo", true));
                      v.push_back(sponsor_chapter(50, 60, "interaction"));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 30, 40},
                                     {"c", "[SponsorBlock]: Sponsor",
                                      "[SponsorBlock]: Interaction Reminder", "c"}),
                  {chapter(20, 50, "", true)});

    // ChapterWithOverlappingSponsors
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({70}, {"c"});
                      v.push_back(sponsor_chapter(10, 30, "sponsor"));
                      v.push_back(sponsor_chapter(20, 50, "selfpromo"));
                      v.push_back(sponsor_chapter(40, 60, "interaction"));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 30, 40, 50, 60, 70},
                                     {"c", "[SponsorBlock]: Sponsor",
                                      "[SponsorBlock]: Sponsor, Unpaid/Self Promotion",
                                      "[SponsorBlock]: Unpaid/Self Promotion",
                                      "[SponsorBlock]: Unpaid/Self Promotion, Interaction Reminder",
                                      "[SponsorBlock]: Interaction Reminder", "c"}),
                  {});

    // ChapterWithOverlappingCuts
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({70}, {"c"});
                      v.push_back(sponsor_chapter(10, 30, "sponsor", true));
                      v.push_back(sponsor_chapter(20, 50, "selfpromo", true));
                      v.push_back(sponsor_chapter(40, 60, "interaction", true));
                      return v;
                  }(),
                  chapters_from_ends({20}, {"c"}),
                  {chapter(10, 60, "", true)});

    // ChapterWithRunsOfOverlappingSponsors
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({170}, {"c"});
                      v.push_back(sponsor_chapter(0, 30, "intro"));
                      v.push_back(sponsor_chapter(20, 50, "sponsor"));
                      v.push_back(sponsor_chapter(40, 60, "selfpromo"));
                      v.push_back(sponsor_chapter(70, 90, "sponsor"));
                      v.push_back(sponsor_chapter(80, 100, "sponsor"));
                      v.push_back(sponsor_chapter(90, 110, "sponsor"));
                      v.push_back(sponsor_chapter(120, 140, "selfpromo"));
                      v.push_back(sponsor_chapter(130, 160, "interaction"));
                      v.push_back(sponsor_chapter(150, 170, "outro"));
                      return v;
                  }(),
                  chapters_from_ends(
                      {20, 30, 40, 50, 60, 70, 110, 120, 130, 140, 150, 160, 170},
                      {"[SponsorBlock]: Intermission/Intro Animation",
                       "[SponsorBlock]: Intermission/Intro Animation, Sponsor",
                       "[SponsorBlock]: Sponsor",
                       "[SponsorBlock]: Sponsor, Unpaid/Self Promotion",
                       "[SponsorBlock]: Unpaid/Self Promotion", "c",
                       "[SponsorBlock]: Sponsor", "c",
                       "[SponsorBlock]: Unpaid/Self Promotion",
                       "[SponsorBlock]: Unpaid/Self Promotion, Interaction Reminder",
                       "[SponsorBlock]: Interaction Reminder",
                       "[SponsorBlock]: Interaction Reminder, Endcards/Credits",
                       "[SponsorBlock]: Endcards/Credits"}),
                  {});

    // ChapterWithRunsOfOverlappingCuts
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({170}, {"c"});
                      v.push_back(chapter(0, 30, "", true));
                      v.push_back(sponsor_chapter(20, 50, "sponsor", true));
                      v.push_back(chapter(40, 60, "", true));
                      v.push_back(sponsor_chapter(70, 90, "sponsor", true));
                      v.push_back(chapter(80, 100, "", true));
                      v.push_back(chapter(90, 110, "", true));
                      v.push_back(sponsor_chapter(120, 140, "sponsor", true));
                      v.push_back(sponsor_chapter(130, 160, "selfpromo", true));
                      v.push_back(chapter(150, 170, "", true));
                      return v;
                  }(),
                  chapters_from_ends({20}, {"c"}),
                  {chapter(0, 60, "", true), chapter(70, 110, "", true),
                   chapter(120, 170, "", true)});

    // OverlappingSponsorsDifferentTitlesAfterCut
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({60}, {"c"});
                      v.push_back(sponsor_chapter(10, 60, "sponsor"));
                      v.push_back(sponsor_chapter(10, 40, "intro"));
                      v.push_back(sponsor_chapter(30, 50, "interaction"));
                      v.push_back(sponsor_chapter(30, 50, "selfpromo", true));
                      v.push_back(sponsor_chapter(40, 50, "interaction"));
                      v.push_back(sponsor_chapter(50, 60, "outro"));
                      return v;
                  }(),
                  chapters_from_ends(
                      {10, 30, 40},
                      {"c", "[SponsorBlock]: Sponsor, Intermission/Intro Animation",
                       "[SponsorBlock]: Sponsor, Endcards/Credits"}),
                  {chapter(30, 50, "", true)});

    // SponsorsNoLongerOverlapAfterCut
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({70}, {"c"});
                      v.push_back(sponsor_chapter(10, 30, "sponsor"));
                      v.push_back(sponsor_chapter(20, 50, "interaction"));
                      v.push_back(sponsor_chapter(30, 50, "selfpromo", true));
                      v.push_back(sponsor_chapter(40, 60, "sponsor"));
                      v.push_back(sponsor_chapter(50, 60, "interaction"));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 40, 50},
                                     {"c", "[SponsorBlock]: Sponsor",
                                      "[SponsorBlock]: Sponsor, Interaction Reminder", "c"}),
                  {chapter(30, 50, "", true)});

    // SponsorsStillOverlapAfterCut
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({70}, {"c"});
                      v.push_back(sponsor_chapter(10, 60, "sponsor"));
                      v.push_back(sponsor_chapter(20, 60, "interaction"));
                      v.push_back(sponsor_chapter(30, 50, "selfpromo", true));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 40, 50},
                                     {"c", "[SponsorBlock]: Sponsor",
                                      "[SponsorBlock]: Sponsor, Interaction Reminder", "c"}),
                  {chapter(30, 50, "", true)});

    // ChapterWithRunsOfOverlappingSponsorsAndCuts
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({200}, {"c"});
                      v.push_back(sponsor_chapter(10, 40, "sponsor"));
                      v.push_back(sponsor_chapter(10, 30, "intro"));
                      v.push_back(chapter(20, 30, "", true));
                      v.push_back(sponsor_chapter(30, 40, "selfpromo"));
                      v.push_back(sponsor_chapter(50, 70, "sponsor"));
                      v.push_back(sponsor_chapter(60, 80, "interaction"));
                      v.push_back(chapter(70, 80, "", true));
                      v.push_back(sponsor_chapter(70, 90, "sponsor"));
                      v.push_back(sponsor_chapter(80, 100, "interaction"));
                      v.push_back(sponsor_chapter(120, 170, "selfpromo"));
                      v.push_back(sponsor_chapter(130, 180, "outro"));
                      v.push_back(chapter(140, 150, "", true));
                      v.push_back(chapter(150, 160, "", true));
                      return v;
                  }(),
                  chapters_from_ends(
                      {10, 20, 30, 40, 50, 70, 80, 100, 110, 130, 140, 160},
                      {"c", "[SponsorBlock]: Sponsor, Intermission/Intro Animation",
                       "[SponsorBlock]: Sponsor, Unpaid/Self Promotion", "c",
                       "[SponsorBlock]: Sponsor",
                       "[SponsorBlock]: Sponsor, Interaction Reminder",
                       "[SponsorBlock]: Interaction Reminder", "c",
                       "[SponsorBlock]: Unpaid/Self Promotion",
                       "[SponsorBlock]: Unpaid/Self Promotion, Endcards/Credits",
                       "[SponsorBlock]: Endcards/Credits", "c"}),
                  {chapter(20, 30, "", true), chapter(70, 80, "", true),
                   chapter(140, 160, "", true)});

    // SponsorOverlapsMultipleChapters
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({20, 40, 60, 80, 100},
                                                  {"c1", "c2", "c3", "c4", "c5"});
                      v.push_back(sponsor_chapter(10, 90, "sponsor"));
                      return v;
                  }(),
                  chapters_from_ends({10, 90, 100}, {"c1", "[SponsorBlock]: Sponsor", "c5"}),
                  {});

    // CutOverlapsMultipleChapters
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({20, 40, 60, 80, 100},
                                                  {"c1", "c2", "c3", "c4", "c5"});
                      v.push_back(chapter(10, 90, "", true));
                      return v;
                  }(),
                  chapters_from_ends({10, 20}, {"c1", "c5"}),
                  {chapter(10, 90, "", true)});

    // SponsorsWithinSomeChaptersAndOverlappingOthers
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({10, 40, 60, 80}, {"c1", "c2", "c3", "c4"});
                      v.push_back(sponsor_chapter(20, 30, "sponsor"));
                      v.push_back(sponsor_chapter(50, 70, "selfpromo"));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 30, 40, 50, 70, 80},
                                     {"c1", "c2", "[SponsorBlock]: Sponsor", "c2", "c3",
                                      "[SponsorBlock]: Unpaid/Self Promotion", "c4"}),
                  {});

    // CutsWithinSomeChaptersAndOverlappingOthers
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({10, 40, 60, 80}, {"c1", "c2", "c3", "c4"});
                      v.push_back(chapter(20, 30, "", true));
                      v.push_back(chapter(50, 70, "", true));
                      return v;
                  }(),
                  chapters_from_ends({10, 30, 40, 50}, {"c1", "c2", "c3", "c4"}),
                  {chapter(20, 30, "", true), chapter(50, 70, "", true)});

    // ChaptersAfterLastSponsor
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({20, 40, 50, 60}, {"c1", "c2", "c3", "c4"});
                      v.push_back(sponsor_chapter(10, 30, "music_offtopic"));
                      return v;
                  }(),
                  chapters_from_ends({10, 30, 40, 50, 60},
                                     {"c1", "[SponsorBlock]: Non-Music Section", "c2", "c3",
                                      "c4"}),
                  {});

    // ChaptersAfterLastCut
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({20, 40, 50, 60}, {"c1", "c2", "c3", "c4"});
                      v.push_back(chapter(10, 30, "", true));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 30, 40}, {"c1", "c2", "c3", "c4"}),
                  {chapter(10, 30, "", true)});

    // SponsorStartsAtChapterStart
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({10, 20, 40}, {"c1", "c2", "c3"});
                      v.push_back(sponsor_chapter(20, 30, "sponsor"));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 30, 40},
                                     {"c1", "c2", "[SponsorBlock]: Sponsor", "c3"}),
                  {});

    // CutStartsAtChapterStart
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({10, 20, 40}, {"c1", "c2", "c3"});
                      v.push_back(chapter(20, 30, "", true));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 30}, {"c1", "c2", "c3"}),
                  {chapter(20, 30, "", true)});

    // SponsorEndsAtChapterEnd
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({10, 30, 40}, {"c1", "c2", "c3"});
                      v.push_back(sponsor_chapter(20, 30, "sponsor"));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 30, 40},
                                     {"c1", "c2", "[SponsorBlock]: Sponsor", "c3"}),
                  {});

    // CutEndsAtChapterEnd
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({10, 30, 40}, {"c1", "c2", "c3"});
                      v.push_back(chapter(20, 30, "", true));
                      return v;
                  }(),
                  chapters_from_ends({10, 20, 30}, {"c1", "c2", "c3"}),
                  {chapter(20, 30, "", true)});

    // SponsorCoincidesWithChapters
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({10, 20, 30, 40}, {"c1", "c2", "c3", "c4"});
                      v.push_back(sponsor_chapter(10, 30, "sponsor"));
                      return v;
                  }(),
                  chapters_from_ends({10, 30, 40}, {"c1", "[SponsorBlock]: Sponsor", "c4"}),
                  {});

    // CutCoincidesWithChapters
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({10, 20, 30, 40}, {"c1", "c2", "c3", "c4"});
                      v.push_back(chapter(10, 30, "", true));
                      return v;
                  }(),
                  chapters_from_ends({10, 20}, {"c1", "c4"}),
                  {chapter(10, 30, "", true)});

    // SponsorsAtVideoBoundaries
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({20, 40, 60}, {"c1", "c2", "c3"});
                      v.push_back(sponsor_chapter(0, 10, "intro"));
                      v.push_back(sponsor_chapter(50, 60, "outro"));
                      return v;
                  }(),
                  chapters_from_ends(
                      {10, 20, 40, 50, 60},
                      {"[SponsorBlock]: Intermission/Intro Animation", "c1", "c2", "c3",
                       "[SponsorBlock]: Endcards/Credits"}),
                  {});

    // CutsAtVideoBoundaries
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({20, 40, 60}, {"c1", "c2", "c3"});
                      v.push_back(chapter(0, 10, "", true));
                      v.push_back(chapter(50, 60, "", true));
                      return v;
                  }(),
                  chapters_from_ends({10, 30, 40}, {"c1", "c2", "c3"}),
                  {chapter(0, 10, "", true), chapter(50, 60, "", true)});

    // SponsorsOverlapChaptersAtVideoBoundaries
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({10, 40, 50}, {"c1", "c2", "c3"});
                      v.push_back(sponsor_chapter(0, 20, "intro"));
                      v.push_back(sponsor_chapter(30, 50, "outro"));
                      return v;
                  }(),
                  chapters_from_ends({20, 30, 50},
                                     {"[SponsorBlock]: Intermission/Intro Animation", "c2",
                                      "[SponsorBlock]: Endcards/Credits"}),
                  {});

    // CutsOverlapChaptersAtVideoBoundaries
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({10, 40, 50}, {"c1", "c2", "c3"});
                      v.push_back(chapter(0, 20, "", true));
                      v.push_back(chapter(30, 50, "", true));
                      return v;
                  }(),
                  chapters_from_ends({10}, {"c2"}),
                  {chapter(0, 20, "", true), chapter(30, 50, "", true)});

    // EverythingSponsored
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({10, 20, 30, 40}, {"c1", "c2", "c3", "c4"});
                      v.push_back(sponsor_chapter(0, 20, "intro"));
                      v.push_back(sponsor_chapter(20, 40, "outro"));
                      return v;
                  }(),
                  chapters_from_ends({20, 40},
                                     {"[SponsorBlock]: Intermission/Intro Animation",
                                      "[SponsorBlock]: Endcards/Credits"}),
                  {});

    // EverythingCut
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({10, 20, 30, 40}, {"c1", "c2", "c3", "c4"});
                      v.push_back(chapter(0, 20, "", true));
                      v.push_back(chapter(20, 40, "", true));
                      return v;
                  }(),
                  {}, {chapter(0, 40, "", true)});

    // TinyChaptersInTheOriginalArePreserved
    check_arrange(pp, chapters_from_ends({0.1, 0.2, 0.3, 0.4}, {"c1", "c2", "c3", "c4"}),
                  chapters_from_ends({0.1, 0.2, 0.3, 0.4}, {"c1", "c2", "c3", "c4"}), {});

    // TinySponsorsAreIgnored
    check_arrange(pp,
                  {sponsor_chapter(0, 0.1, "intro"), chapter(0.1, 0.2, "c1"),
                   sponsor_chapter(0.2, 0.3, "sponsor"), chapter(0.3, 0.4, "c2"),
                   sponsor_chapter(0.4, 0.5, "outro")},
                  chapters_from_ends({0.3, 0.5}, {"c1", "c2"}), {});

    // TinyChaptersResultingFromCutsAreIgnored
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({2, 3, 3.5}, {"c1", "c2", "c3"});
                      v.push_back(chapter(1.5, 2.5, "", true));
                      return v;
                  }(),
                  chapters_from_ends({2, 2.5}, {"c1", "c3"}),
                  {chapter(1.5, 2.5, "", true)});

    // SingleTinyChapterIsPreserved
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({2}, {"c"});
                      v.push_back(chapter(0.5, 2, "", true));
                      return v;
                  }(),
                  chapters_from_ends({0.5}, {"c"}),
                  {chapter(0.5, 2, "", true)});

    // TinyChapterAtTheStartPrependedToTheNext
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({2, 4}, {"c1", "c2"});
                      v.push_back(chapter(0.5, 2, "", true));
                      return v;
                  }(),
                  chapters_from_ends({2.5}, {"c2"}),
                  {chapter(0.5, 2, "", true)});

    // TinyChaptersResultingFromSponsorOverlapAreIgnored
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({1, 3, 4}, {"c1", "c2", "c3"});
                      v.push_back(sponsor_chapter(1.5, 2.5, "sponsor"));
                      return v;
                  }(),
                  chapters_from_ends({1.5, 2.5, 4},
                                     {"c1", "[SponsorBlock]: Sponsor", "c3"}),
                  {});

    // TinySponsorsOverlapsAreIgnored
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({2, 3, 5}, {"c1", "c2", "c3"});
                      v.push_back(sponsor_chapter(1, 3, "sponsor"));
                      v.push_back(sponsor_chapter(2.5, 4, "selfpromo"));
                      return v;
                  }(),
                  chapters_from_ends({1, 3, 4, 5},
                                     {"c1", "[SponsorBlock]: Sponsor",
                                      "[SponsorBlock]: Unpaid/Self Promotion", "c3"}),
                  {});

    // TinySponsorsPrependedToTheNextSponsor
    check_arrange(pp,
                  [&] {
                      auto v = chapters_from_ends({4}, {"c"});
                      v.push_back(sponsor_chapter(1.5, 2, "sponsor"));
                      v.push_back(sponsor_chapter(2, 4, "selfpromo"));
                      return v;
                  }(),
                  chapters_from_ends({1.5, 4}, {"c", "[SponsorBlock]: Unpaid/Self Promotion"}),
                  {});

    // SmallestSponsorInTheOverlapGetsNamed
    {
        ModifyChaptersPP pp2(&ydl);
        pp2.set_sponsorblock_chapter_title("[SponsorBlock]: %(name)s");
        check_arrange(pp2,
                      [&] {
                          auto v = chapters_from_ends({10}, {"c"});
                          v.push_back(sponsor_chapter(2, 8, "sponsor"));
                          v.push_back(sponsor_chapter(4, 6, "selfpromo"));
                          return v;
                      }(),
                      chapters_from_ends({2, 4, 6, 8, 10},
                                         {"c", "[SponsorBlock]: Sponsor",
                                          "[SponsorBlock]: Unpaid/Self Promotion",
                                          "[SponsorBlock]: Sponsor", "c"}),
                      {});
    }

    // ---- _make_concat_opts + _concat_spec ----
    {
        auto opts = pp.make_concat_opts({chapter(1, 2, "s1"), chapter(10, 20, "s2")}, 30);
        std::string expected =
            "ffconcat version 1.0\n"
            "file 'file:test'\n"
            "outpoint 1.000000\n"
            "file 'file:test'\n"
            "inpoint 2.000000\n"
            "outpoint 10.000000\n"
            "file 'file:test'\n"
            "inpoint 20.000000\n";
        CHECK_EQ(ModifyChaptersPP::concat_spec({"test", "test", "test"}, opts), expected);
    }
    {
        auto opts = pp.make_concat_opts({chapter(0, 1, "s1"), chapter(10, 20, "s2")}, 30);
        std::string expected =
            "ffconcat version 1.0\n"
            "file 'file:test'\n"
            "inpoint 1.000000\n"
            "outpoint 10.000000\n"
            "file 'file:test'\n"
            "inpoint 20.000000\n";
        CHECK_EQ(ModifyChaptersPP::concat_spec({"test", "test"}, opts), expected);
    }
    {
        auto opts = pp.make_concat_opts({chapter(1, 2, "s1"), chapter(10, 20, "s2")}, 20);
        std::string expected =
            "ffconcat version 1.0\n"
            "file 'file:test'\n"
            "outpoint 1.000000\n"
            "file 'file:test'\n"
            "inpoint 2.000000\n"
            "outpoint 10.000000\n";
        CHECK_EQ(ModifyChaptersPP::concat_spec({"test", "test"}, opts), expected);
    }

    // ---- _quote_for_ffmpeg ----
    CHECK_EQ(ModifyChaptersPP::quote_for_ffmpeg("special ' ''characters'''galore"),
             "'special '\\'' '\\'\\''characters'\\'\\'\\''galore'");
    CHECK_EQ(ModifyChaptersPP::quote_for_ffmpeg("'''special ' characters ' galore"),
             "\\'\\'\\''special '\\'' characters '\\'' galore'");
    CHECK_EQ(ModifyChaptersPP::quote_for_ffmpeg("special ' characters ' galore'''"),
             "'special '\\'' characters '\\'' galore'\\'\\'\\'");

    // ---- duration_mismatch ----
    CHECK(ModifyChaptersPP::duration_mismatch(100, 100).value_or(true) == false);
    CHECK(ModifyChaptersPP::duration_mismatch(100, 103).value_or(false) == true);
    CHECK(!ModifyChaptersPP::duration_mismatch(std::nullopt, 100).has_value());
    CHECK(!ModifyChaptersPP::duration_mismatch(0, 100).has_value());

    // ---- mark_chapters_to_remove ----
    {
        ModifyChaptersPP pp3(&ydl, {"Intro"}, {"sponsor"}, {{50, 60}});
        Value s1 = sponsor_chapter(10, 20, "sponsor");
        s1.set("category", Value("sponsor"));
        Value s2 = sponsor_chapter(25, 35, "intro");
        s2.set("category", Value("intro"));
        auto [chs, spons] = pp3.mark_chapters_to_remove(
            chapters_from_ends({30, 60}, {"Intro part", "Main"}), {s1, s2});
        CHECK(chs[0].find("remove") != nullptr);
        CHECK(chs[1].find("remove") == nullptr);
        CHECK(spons[0].find("remove") != nullptr);
        CHECK(spons[1].find("remove") == nullptr);
        CHECK_EQ(spons.size(), 3u);  // + manually_removed range
        CHECK_EQ(spons[2].get_string("category"), "manually_removed");
        CHECK_EQ(spons[2].get_number("start_time"), 50);
    }

    // ---- run_impl with a fake FfmpegRunner ----
    {
        std::string dir = "/tmp/ytdlp_mc_run";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir);
        std::string file = dir + "/v.mp4";
        {
            std::ofstream out(file, std::ios::binary);
            out << "video-bytes";
        }
        FfmpegRunner runner;
        runner.real_duration = [](const std::string&) { return std::optional<double>(70); };
        std::vector<std::string> concats;
        runner.concat_files = [&](const std::vector<std::string>& in_files,
                                  const std::string& out_file,
                                  const std::vector<ConcatOpts>& opts) {
            concats = in_files;
            std::ofstream o(out_file, std::ios::binary);
            o << "cut-video";
            (void)opts;
        };
        ModifyChaptersPP pp_run(&ydl, {}, {"sponsor"}, {}, "[SponsorBlock]: %(category_names)l",
                                false, runner);
        Value info = Value::object({
            {"filepath", Value(file)},
            {"title", Value("vid")},
            {"duration", Value(70)},
            {"vcodec", Value("h264")},
            {"chapters", Value::array({chapter(0, 70, "c")})},
            {"sponsorblock_chapters",
             Value::array({[&] {
                 Value s = sponsor_chapter(10, 20, "sponsor");
                 s.set("category", Value("sponsor"));
                 return s;
             }()})},
        });
        auto [files, out] = pp_run.run_wrapped(std::move(info));
        CHECK_EQ(files.size(), 1u);
        CHECK(files[0].find("uncut") != std::string::npos);
        CHECK(std::filesystem::exists(file));
        CHECK_EQ(concats.size(), 2u);  // [in_file] * len(concat_opts)
        CHECK_EQ(out.get_number("duration"), 60);
        const Value* chs = out.find("chapters");
        CHECK(chs && chs->as_array().size() == 1);
        CHECK_EQ(chs->as_array()[0].get_number("end_time"), 60);
        std::ifstream in(file);
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK_EQ(content, "cut-video");
        std::filesystem::remove_all(dir, ec);
    }
    {
        // Already cut: real duration equals the post-cut duration.
        FfmpegRunner runner;
        runner.real_duration = [](const std::string&) { return std::optional<double>(40); };
        bool concat_called = false;
        runner.concat_files = [&](const std::vector<std::string>&,
                                  const std::string&, const std::vector<ConcatOpts>&) {
            concat_called = true;
        };
        ModifyChaptersPP pp_run(&ydl, {"Intro"}, {}, {}, "[SponsorBlock]: %(category_names)l",
                                false, runner);
        Value info = Value::object({
            {"filepath", Value("/tmp/nope.mp4")},
            {"title", Value("vid")},
            {"duration", Value(70)},
            {"chapters",
             Value::array({chapter(0, 30, "Intro", true), chapter(30, 70, "Main")})},
        });
        // mark step: the Intro chapter is removed, new duration 40 == real.
        auto [files, out] = pp_run.run_wrapped(std::move(info));
        CHECK(!concat_called);
        CHECK(files.empty());
    }
    {
        // Images are skipped (_restrict_to(images=False)).
        FfmpegRunner runner;
        runner.real_duration = [](const std::string&) { return std::optional<double>(10); };
        ModifyChaptersPP pp_run(&ydl, {"x"}, {}, {}, "[SponsorBlock]: %(category_names)l", false,
                                runner);
        Value info = Value::object({
            {"filepath", Value("/tmp/nope.png")},
            {"title", Value("pic")},
            {"vcodec", Value("none")},
            {"acodec", Value("none")},
            {"chapters", Value::array({chapter(0, 10, "Intro", true)})},
        });
        auto [files, out] = pp_run.run_wrapped(std::move(info));
        CHECK(files.empty());
        CHECK(out.find("chapters")->as_array().size() == 1);
    }

    return test_finish("modify_chapters");
}
