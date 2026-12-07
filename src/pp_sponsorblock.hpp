// Port of yt_dlp/postprocessor/sponsorblock.py (105 lines).
// FFmpegPostProcessor is core and is NOT ported; SponsorBlockPP here
// inherits PostProcessor directly (its run() never touches ffmpeg).
// The SponsorBlock API fetch goes through PostProcessor::download_json,
// i.e. the injected PpYdl::urlopen (same pattern as update.cpp).
// Differences from Python (deliberate):
//  - If the info dict has no duration but a segment carries a
//    videoDuration, Python raises TypeError inside duration_filter;
//    here the segment is dropped instead.
#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "infodict.hpp"
#include "postprocessor.hpp"

namespace ytdlp {

class SponsorBlockPP : public PostProcessor {
public:
    SponsorBlockPP(PpYdl* ydl, std::vector<std::string> cats = {},
                   std::string api = "https://sponsor.ajay.app");

    std::pair<std::vector<std::string>, Value> run_impl(Value info) override;

    // https://wiki.sponsor.ajay.app/w/Types
    static const std::vector<std::pair<std::string, std::string>>& categories();
    static const std::vector<std::pair<std::string, std::string>>& poi_categories();
    static const std::vector<std::pair<std::string, std::string>>& non_skippable_categories();
    static const std::vector<std::pair<std::string, std::string>>& extractors();

    // Pure logic, also used by ModifyChaptersPP tests.
    struct Segment {
        double start = 0;
        double end = 0;
        std::string category;
        std::string description;
        std::string action_type;
        std::optional<double> video_duration;
    };
    // duration_filter + to_chapter over already-fetched segments.
    std::vector<Value> sponsor_chapters_from_segments(const std::vector<Segment>& segments,
                                                      std::optional<double> duration);
    // URL built for a video id (hash prefix + query), for tests.
    std::string segments_url(const std::string& video_id, const std::string& service) const;
    // Fetch + filter by videoID.
    std::vector<Segment> get_sponsor_segments(const std::string& video_id,
                                              const std::string& service);

    const std::vector<std::string>& active_categories() const { return categories_; }
    const std::string& api_url() const { return api_url_; }

private:
    std::vector<std::string> categories_;
    std::string api_url_;
};

}  // namespace ytdlp
