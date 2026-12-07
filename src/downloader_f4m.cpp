// Port of yt_dlp/downloader/f4m.py (F4mFD + FlvReader).
#include "downloader_f4m.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <deque>
#include <thread>

#include "cookies.hpp"  // base64_decode_bytes
#include "utils_errors.hpp"
#include "utils_html.hpp"  // fix_xml_ampersands
#include "utils_url.hpp"

namespace ytdlp {
namespace {

// ---- FlvReader helpers ----
uint32_t be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
uint64_t be64(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v = (v << 8) | p[i];
    return v;
}

void append_u32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back((uint8_t)(v >> 24));
    out.push_back((uint8_t)(v >> 16));
    out.push_back((uint8_t)(v >> 8));
    out.push_back((uint8_t)v);
}

// ---- Minimal namespace-aware XML tree (ElementTree subset) ----
std::string decode_entities_local(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '&') {
            size_t semi = s.find(';', i);
            if (semi == std::string::npos) {
                out += s[i++];
                continue;
            }
            std::string ent = s.substr(i + 1, semi - i - 1);
            if (ent == "amp") out += '&';
            else if (ent == "lt") out += '<';
            else if (ent == "gt") out += '>';
            else if (ent == "quot") out += '"';
            else if (ent == "apos") out += '\'';
            else if (!ent.empty() && ent[0] == '#') {
                long code = 0;
                try {
                    code = std::stol(ent[1] == 'x' ? ent.substr(2) : ent.substr(1),
                                     nullptr, ent[1] == 'x' ? 16 : 10);
                } catch (...) {
                    code = 0;
                }
                if (code > 0 && code < 0x80) out += (char)code;
                else if (code >= 0x80) {
                    // minimal UTF-8 encode for the common range
                    if (code < 0x800) {
                        out += (char)(0xC0 | (code >> 6));
                        out += (char)(0x80 | (code & 0x3F));
                    } else {
                        out += (char)(0xE0 | (code >> 12));
                        out += (char)(0x80 | ((code >> 6) & 0x3F));
                        out += (char)(0x80 | (code & 0x3F));
                    }
                }
            } else {
                out += s.substr(i, semi - i + 1);
            }
            i = semi + 1;
        } else {
            out += s[i++];
        }
    }
    return out;
}

struct XmlElement {
    std::string ns;
    std::string local;
    std::map<std::string, std::string> attrib;  // local name -> value
    std::string text;
    std::vector<XmlElement> children;

    const XmlElement* find(const std::string& ns_, const std::string& local_) const {
        for (const auto& c : children) {
            if (c.ns == ns_ && c.local == local_) return &c;
        }
        return nullptr;
    }
    std::vector<const XmlElement*> findall(const std::string& ns_, const std::string& local_) const {
        std::vector<const XmlElement*> out;
        for (const auto& c : children) {
            if (c.ns == ns_ && c.local == local_) out.push_back(&c);
        }
        return out;
    }
};

struct XmlParser {
    const std::string& s;
    size_t pos = 0;
    explicit XmlParser(const std::string& text) : s(text) {}

    [[noreturn]] void fail(const std::string& msg) { throw DownloadError("XML parse error: " + msg); }

    void skip_misc() {
        while (true) {
            while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\n' || s[pos] == '\r')) ++pos;
            if (s.compare(pos, 2, "<?") == 0) {
                size_t e = s.find("?>", pos);
                if (e == std::string::npos) fail("unterminated processing instruction");
                pos = e + 2;
            } else if (s.compare(pos, 4, "<!--") == 0) {
                size_t e = s.find("-->", pos);
                if (e == std::string::npos) fail("unterminated comment");
                pos = e + 3;
            } else if (s.compare(pos, 9, "<!DOCTYPE") == 0) {
                size_t e = s.find('>', pos);
                if (e == std::string::npos) fail("unterminated doctype");
                pos = e + 1;
            } else {
                break;
            }
        }
    }

    std::string parse_name() {
        size_t start = pos;
        while (pos < s.size() && (std::isalnum((unsigned char)s[pos]) || s[pos] == '_' ||
                                  s[pos] == '-' || s[pos] == '.' || s[pos] == ':')) {
            ++pos;
        }
        if (pos == start) fail("expected element/attribute name");
        return s.substr(start, pos - start);
    }

    // Split prefix:local; resolve the namespace from the scope map.
    std::pair<std::string, std::string> resolve_name(
        const std::string& name, const std::map<std::string, std::string>& scope) {
        size_t colon = name.find(':');
        if (colon == std::string::npos) {
            auto it = scope.find("");
            return {it == scope.end() ? "" : it->second, name};
        }
        std::string prefix = name.substr(0, colon);
        auto it = scope.find(prefix);
        return {it == scope.end() ? "" : it->second, name.substr(colon + 1)};
    }

    XmlElement parse_element(std::map<std::string, std::string> scope) {
        // s[pos] == '<'
        ++pos;
        std::string qname = parse_name();
        XmlElement el;
        std::tie(el.ns, el.local) = resolve_name(qname, scope);
        // Attributes (xmlns declarations update the scope for children).
        std::map<std::string, std::string> child_scope = scope;
        bool self_closing = false;
        while (true) {
            while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\n' || s[pos] == '\r')) ++pos;
            if (pos >= s.size()) fail("unexpected end of input in tag");
            if (s.compare(pos, 2, "/>") == 0) {
                pos += 2;
                self_closing = true;
                break;
            }
            if (s[pos] == '>') {
                ++pos;
                break;
            }
            std::string aname = parse_name();
            while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t')) ++pos;
            if (pos >= s.size() || s[pos] != '=') fail("expected '=' after attribute");
            ++pos;
            while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t')) ++pos;
            if (pos >= s.size() || (s[pos] != '"' && s[pos] != '\'')) fail("expected quoted value");
            char quote = s[pos++];
            size_t start = pos;
            size_t end = s.find(quote, pos);
            if (end == std::string::npos) fail("unterminated attribute value");
            std::string aval = decode_entities_local(s.substr(start, end - start));
            pos = end + 1;
            if (aname == "xmlns") {
                child_scope[""] = aval;
            } else if (aname.rfind("xmlns:", 0) == 0) {
                child_scope[aname.substr(6)] = aval;
            } else {
                size_t colon = aname.find(':');
                std::string local = colon == std::string::npos ? aname : aname.substr(colon + 1);
                el.attrib[local] = aval;
            }
        }
        if (self_closing) return el;
        // Children / text.
        while (true) {
            if (pos >= s.size()) fail("unexpected end of input in element");
            if (s.compare(pos, 2, "</") == 0) {
                pos += 2;
                std::string close = parse_name();
                while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t')) ++pos;
                if (pos >= s.size() || s[pos] != '>') fail("expected '>' in close tag");
                ++pos;
                if (close != qname) fail("mismatched close tag: " + close);
                return el;
            }
            if (s.compare(pos, 4, "<!--") == 0) {
                size_t e = s.find("-->", pos);
                if (e == std::string::npos) fail("unterminated comment");
                pos = e + 3;
                continue;
            }
            if (s.compare(pos, 9, "<![CDATA[") == 0) {
                size_t e = s.find("]]>", pos);
                if (e == std::string::npos) fail("unterminated CDATA");
                el.text += s.substr(pos + 9, e - (pos + 9));
                pos = e + 3;
                continue;
            }
            if (s[pos] == '<') {
                el.children.push_back(parse_element(child_scope));
                continue;
            }
            size_t lt = s.find('<', pos);
            std::string chunk = s.substr(pos, lt == std::string::npos ? std::string::npos : lt - pos);
            el.text += decode_entities_local(chunk);
            pos = lt == std::string::npos ? s.size() : lt;
        }
    }
};

XmlElement parse_xml_document(const std::string& text) {
    XmlParser p(text);
    p.skip_misc();
    if (p.pos >= text.size() || text[p.pos] != '<') p.fail("no root element");
    return p.parse_element({});
}

// xpath_text(doc, path): text of the first matching child (1.0 or 2.0 ns).
std::optional<std::string> xpath_text_local(const XmlElement& doc, const std::string& local) {
    for (int ver : {1, 2}) {
        std::string ns = "http://ns.adobe.com/f4m/" + std::to_string(ver) + ".0";
        if (const XmlElement* e = doc.find(ns, local)) return e->text;
    }
    return std::nullopt;
}

}  // namespace

// ---- FlvReader ----
std::vector<uint8_t> FlvReader::read_bytes(size_t n) {
    if (pos_ + n > data_.size()) {
        throw DataTruncatedError("FlvReader error: need " + std::to_string(n) +
                                 " bytes while only " + std::to_string(data_.size() - pos_) +
                                 " bytes got");
    }
    std::vector<uint8_t> out(data_.begin() + (long)pos_, data_.begin() + (long)(pos_ + n));
    pos_ += n;
    return out;
}

uint64_t FlvReader::read_unsigned_long_long() {
    auto b = read_bytes(8);
    return be64(b.data());
}
uint32_t FlvReader::read_unsigned_int() {
    auto b = read_bytes(4);
    return be32(b.data());
}
uint8_t FlvReader::read_unsigned_char() {
    auto b = read_bytes(1);
    return b[0];
}
std::vector<uint8_t> FlvReader::read_string() {
    std::vector<uint8_t> res;
    while (true) {
        auto c = read_bytes(1);
        if (c[0] == 0) break;
        res.push_back(c[0]);
    }
    return res;
}

std::tuple<uint64_t, std::string, std::vector<uint8_t>> FlvReader::read_box_info() {
    uint64_t real_size = read_unsigned_int();
    auto type_bytes = read_bytes(4);
    std::string box_type(type_bytes.begin(), type_bytes.end());
    size_t header_end = 8;
    if (real_size == 1) {
        real_size = read_unsigned_long_long();
        header_end = 16;
    }
    std::vector<uint8_t> box_data;
    if (real_size == 0) {
        // size 0: box extends to end of file (Python: read(-8) reads all).
        box_data = read_bytes(data_.size() - pos_);
    } else if (real_size >= header_end) {
        box_data = read_bytes((size_t)(real_size - header_end));
    } else {
        box_data = read_bytes(0);
    }
    return {real_size, box_type, box_data};
}

FlvReader::AsrtInfo FlvReader::read_asrt() {
    read_unsigned_char();  // version
    read_bytes(3);         // flags
    uint8_t quality_entry_count = read_unsigned_char();
    for (uint8_t i = 0; i < quality_entry_count; ++i) read_string();
    uint32_t segment_run_count = read_unsigned_int();
    AsrtInfo out;
    for (uint32_t i = 0; i < segment_run_count; ++i) {
        uint32_t first_segment = read_unsigned_int();
        uint32_t fragments_per_segment = read_unsigned_int();
        out.segment_run.emplace_back(first_segment, fragments_per_segment);
    }
    return out;
}

FlvReader::AfrtInfo FlvReader::read_afrt() {
    read_unsigned_char();  // version
    read_bytes(3);         // flags
    read_unsigned_int();   // time scale
    uint8_t quality_entry_count = read_unsigned_char();
    for (uint8_t i = 0; i < quality_entry_count; ++i) read_string();
    uint32_t fragments_count = read_unsigned_int();
    AfrtInfo out;
    for (uint32_t i = 0; i < fragments_count; ++i) {
        AfrtFragment f;
        f.first = read_unsigned_int();
        f.ts = read_unsigned_long_long();
        f.duration = read_unsigned_int();
        if (f.duration == 0) f.discontinuity_indicator = read_unsigned_char();
        out.fragments.push_back(f);
    }
    return out;
}

FlvReader::BootInfo FlvReader::read_abst() {
    read_unsigned_char();  // version
    read_bytes(3);         // flags
    read_unsigned_int();   // BootstrapinfoVersion
    uint8_t flags = read_unsigned_char();
    bool live = (flags & 0x20) != 0;
    read_unsigned_int();   // time scale
    read_unsigned_long_long();  // CurrentMediaTime
    read_unsigned_long_long();  // SmpteTimeCodeOffset
    read_string();  // MovieIdentifier
    uint8_t server_count = read_unsigned_char();
    for (uint8_t i = 0; i < server_count; ++i) read_string();
    uint8_t quality_count = read_unsigned_char();
    for (uint8_t i = 0; i < quality_count; ++i) read_string();
    read_string();  // DrmData
    read_string();  // MetaData
    uint8_t segments_count = read_unsigned_char();
    BootInfo out;
    out.live = live;
    for (uint8_t i = 0; i < segments_count; ++i) {
        auto [_sz, box_type, box_data] = read_box_info();
        if (box_type != "asrt") throw std::runtime_error("FlvReader: expected asrt box");
        out.segments.push_back(FlvReader(box_data).read_asrt());
    }
    uint8_t fragments_run_count = read_unsigned_char();
    for (uint8_t i = 0; i < fragments_run_count; ++i) {
        auto [_sz, box_type, box_data] = read_box_info();
        if (box_type != "afrt") throw std::runtime_error("FlvReader: expected afrt box");
        out.fragments.push_back(FlvReader(box_data).read_afrt());
    }
    return out;
}

FlvReader::BootInfo FlvReader::read_bootstrap_info() {
    auto [_sz, box_type, box_data] = read_box_info();
    if (box_type != "abst") throw std::runtime_error("FlvReader: expected abst box");
    return FlvReader(box_data).read_abst();
}

FlvReader::BootInfo read_bootstrap_info(const std::vector<uint8_t>& bootstrap_bytes) {
    return FlvReader(bootstrap_bytes).read_bootstrap_info();
}

std::vector<std::pair<long long, long long>> build_fragments_list(
    const FlvReader::BootInfo& boot_info) {
    if (boot_info.segments.empty() || boot_info.fragments.empty() ||
        boot_info.fragments[0].fragments.empty()) {
        throw DownloadError("F4M: bootstrap info has no fragments");
    }
    std::vector<std::pair<long long, long long>> res;
    const auto& segment_run_table = boot_info.segments[0];
    const auto& fragment_run_entry_table = boot_info.fragments[0].fragments;
    long long fragments_counter = fragment_run_entry_table[0].first;
    for (const auto& [segment, fragments_count_in] : segment_run_table.segment_run) {
        uint32_t fragments_count = fragments_count_in;
        // Live HDS streams may report 0xFFFFFFFF fragments; cap it.
        if (fragments_count == 4294967295u && boot_info.live) fragments_count = 2;
        for (uint32_t i = 0; i < fragments_count; ++i) {
            res.emplace_back(segment, fragments_counter++);
        }
    }
    if (boot_info.live && res.size() > 2) res = {res[res.size() - 2], res[res.size() - 1]};
    return res;
}

void write_flv_header(OutputSink& stream) {
    std::vector<uint8_t> header = {'F', 'L', 'V', 0x01, 0x05, 0x00, 0x00, 0x00,
                                   0x09, 0x00, 0x00, 0x00, 0x00};
    stream.write(header);
}

void write_metadata_tag(OutputSink& stream,
                        const std::optional<std::vector<uint8_t>>& metadata) {
    if (!metadata) return;
    std::vector<uint8_t> tag;
    tag.push_back(0x12);  // SCRIPT_TAG
    uint32_t len = (uint32_t)metadata->size();
    tag.push_back((uint8_t)(len >> 16));
    tag.push_back((uint8_t)(len >> 8));
    tag.push_back((uint8_t)len);
    for (int i = 0; i < 7; ++i) tag.push_back(0);
    tag.insert(tag.end(), metadata->begin(), metadata->end());
    append_u32(tag, 11 + len);
    stream.write(tag);
}

namespace {

const char* kF4mNs1 = "http://ns.adobe.com/f4m/1.0";

std::string trim_local2(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace((unsigned char)s[a])) ++a;
    size_t b = s.size();
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::string strip_ws_local(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (!std::isspace((unsigned char)c)) out += c;
    }
    return out;
}

std::optional<std::string> get_base_url_local(const XmlElement& doc) {
    auto v = xpath_text_local(doc, "baseURL");
    if (!v) return std::nullopt;
    std::string t = trim_local2(*v);
    return t.empty() ? std::nullopt : std::optional<std::string>(t);
}

}  // namespace

F4mFD::F4mFD(YdlHooks hooks, Value params, UrlOpener urlopen)
    : FragmentFD(std::move(hooks), std::move(params), std::move(urlopen)) {}

namespace {

std::vector<const XmlElement*> get_unencrypted_media(
    const XmlElement& doc, bool allow_unplayable,
    const std::function<void(const std::string&)>& report_error) {
    auto media = doc.findall(kF4mNs1, "media");
    if (media.empty()) {
        report_error("No media found");
        return {};
    }
    if (!allow_unplayable) {
        auto drm = doc.findall(kF4mNs1, "drmAdditionalHeader");
        auto drm_set = doc.findall(kF4mNs1, "drmAdditionalHeaderSet");
        for (const XmlElement* e : drm) {
            if (e->attrib.find("id") == e->attrib.end()) report_error("Missing ID in f4m DRM");
        }
        for (const XmlElement* e : drm_set) {
            if (e->attrib.find("id") == e->attrib.end()) report_error("Missing ID in f4m DRM");
        }
        std::vector<const XmlElement*> kept;
        for (const XmlElement* m : media) {
            if (m->attrib.find("drmAdditionalHeaderId") == m->attrib.end() &&
                m->attrib.find("drmAdditionalHeaderSetId") == m->attrib.end()) {
                kept.push_back(m);
            }
        }
        media = kept;
    }
    if (media.empty()) report_error("Unsupported DRM");
    return media;
}

}  // namespace

bool F4mFD::real_download(const std::string& filename, const Value& info_dict) {
    std::string man_url = info_dict.get_string("url");
    std::optional<double> requested_bitrate;
    if (const Value* tbr = info_dict.find("tbr")) {
        if (tbr->is_number()) requested_bitrate = tbr->as_number();
    }
    to_screen("[f4m] Downloading f4m manifest");

    auto urlh = urlopen_request(prepare_url(info_dict, man_url));
    man_url = urlh->url();
    std::vector<uint8_t> raw = urlh->read();
    std::string manifest = trim_local2(fix_xml_ampersands(std::string(raw.begin(), raw.end())));

    XmlElement doc = parse_xml_document(manifest);
    bool allow_unplayable = param_bool("allow_unplayable_formats", false);
    auto media_list = get_unencrypted_media(doc, allow_unplayable,
                                            [this](const std::string& m) { report_error(m); });
    if (media_list.empty()) return false;

    std::vector<std::pair<long long, const XmlElement*>> formats;
    for (const XmlElement* m : media_list) {
        long long bitrate = -1;
        auto it = m->attrib.find("bitrate");
        if (it != m->attrib.end()) {
            try {
                bitrate = std::stoll(it->second);
            } catch (...) {
                bitrate = -1;
            }
        }
        formats.emplace_back(bitrate, m);
    }
    const XmlElement* media = nullptr;
    if (!requested_bitrate || formats.size() == 1) {
        std::sort(formats.begin(), formats.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        media = formats.back().second;
    } else {
        for (const auto& [br, m] : formats) {
            if ((double)br == *requested_bitrate) {
                media = m;
                break;
            }
        }
        if (!media) throw DownloadError("F4M: no media with requested bitrate");
    }

    std::string man_base_url = get_base_url_local(doc).value_or(man_url);
    auto url_it = media->attrib.find("url");
    if (url_it == media->attrib.end()) throw DownloadError("F4M: media has no url");
    std::string base_url;
    {
        auto u = urljoin(man_base_url, url_it->second);
        base_url = u ? *u : url_it->second;
    }
    const XmlElement* bootstrap_node = doc.find(kF4mNs1, "bootstrapInfo");
    if (!bootstrap_node) throw DownloadError("F4M: manifest has no bootstrapInfo");

    // _parse_bootstrap_node
    FlvReader::BootInfo boot_info;
    std::optional<std::string> bootstrap_url;
    auto get_bootstrap_from_url = [this](const std::string& url) {
        auto resp = urlopen_request(Request(url));
        return read_bootstrap_info(resp->read());
    };
    std::function<std::vector<std::pair<long long, long long>>(const std::string&, long long)>
        update_live_fragments = [&](const std::string& url, long long latest_fragment) {
            std::vector<std::pair<long long, long long>> list;
            int retries = 30;
            while (list.empty() && retries > 0) {
                auto bi = get_bootstrap_from_url(url);
                for (const auto& f : build_fragments_list(bi)) {
                    if (f.second > latest_fragment) list.push_back(f);
                }
                if (list.empty()) {
                    std::this_thread::sleep_for(std::chrono::seconds(5));
                    --retries;
                }
            }
            if (list.empty()) report_error("Failed to update fragments");
            return list;
        };
    {
        auto bu_it = bootstrap_node->attrib.find("url");
        if (bu_it != bootstrap_node->attrib.end()) {
            auto u = urljoin(man_base_url, bu_it->second);
            bootstrap_url = u ? *u : bu_it->second;
            boot_info = get_bootstrap_from_url(*bootstrap_url);
        } else {
            std::vector<uint8_t> bootstrap = base64_decode_bytes(strip_ws_local(bootstrap_node->text));
            boot_info = read_bootstrap_info(bootstrap);
        }
    }
    bool live = boot_info.live;
    std::optional<std::vector<uint8_t>> metadata;
    if (const XmlElement* metadata_node = media->find(kF4mNs1, "metadata")) {
        metadata = base64_decode_bytes(strip_ws_local(metadata_node->text));
    }

    std::vector<std::pair<long long, long long>> fragments_list = build_fragments_list(boot_info);
    bool test = param_bool("test", false);
    if (test && !fragments_list.empty()) fragments_list.resize(1);
    long long total_frags = (long long)fragments_list.size();
    std::optional<std::string> akamai_pv = xpath_text_local(doc, "pv-2.0");

    FragCtx ctx;
    ctx.filename = filename;
    ctx.total_frags = total_frags;
    ctx.live = live ? LiveMode::Yes : LiveMode::No;

    prepare_frag_download(ctx);

    OutputSink* dest_stream = ctx.dest_stream.get();
    if (ctx.complete_frags_downloaded_bytes == 0 && dest_stream) {
        write_flv_header(*dest_stream);
        if (!live) write_metadata_tag(*dest_stream, metadata);
    }

    ParsedUrl base_url_parsed = url_parse(base_url);
    start_frag_download(ctx, info_dict);

    std::deque<std::pair<long long, long long>> queue(fragments_list.begin(), fragments_list.end());
    long long frag_index = 0;
    while (!queue.empty()) {
        auto [seg_i, frag_i] = queue.front();
        queue.pop_front();
        ++frag_index;
        if (frag_index <= ctx.fragment_index) continue;
        std::string name = "Seg" + std::to_string(seg_i) + "-Frag" + std::to_string(frag_i);
        std::vector<std::string> query;
        if (!base_url_parsed.query.empty()) query.push_back(base_url_parsed.query);
        if (akamai_pv) {
            std::string pv = trim_local2(*akamai_pv);
            while (!pv.empty() && pv.back() == ';') pv.pop_back();
            if (!pv.empty()) query.push_back(pv);
        }
        std::string eps = info_dict.get_string("extra_param_to_segment_url");
        if (!eps.empty()) query.push_back(eps);
        ParsedUrl frag_url_parsed = base_url_parsed;
        frag_url_parsed.path = base_url_parsed.path + name;
        std::string q;
        for (size_t i = 0; i < query.size(); ++i) {
            if (i) q += '&';
            q += query[i];
        }
        frag_url_parsed.query = q;
        std::string frag_url = url_unparse(frag_url_parsed);

        bool success = download_fragment(ctx, frag_url, info_dict);
        if (!success) return false;
        auto down_data = read_fragment(ctx);
        if (!down_data) return false;
        FlvReader reader(*down_data);
        while (true) {
            std::string box_type;
            std::vector<uint8_t> box_data;
            try {
                auto [_sz, bt, bd] = reader.read_box_info();
                box_type = bt;
                box_data = bd;
            } catch (const DataTruncatedError&) {
                if (test) {
                    // In tests, segments may be truncated; write as is.
                    if (dest_stream) dest_stream->write(*down_data);
                    break;
                }
                throw;
            }
            if (box_type == "mdat") {
                append_fragment(ctx, box_data);
                break;
            }
        }

        if (queue.empty() && !test && live && bootstrap_url) {
            auto fresh = update_live_fragments(*bootstrap_url, frag_i);
            total_frags += (long long)fresh.size();
            if (!fresh.empty() && fresh[0].second > frag_i + 1) {
                report_warning("Missed " + std::to_string(fresh[0].second - (frag_i + 1)) +
                               " fragments");
            }
            for (const auto& f : fresh) queue.push_back(f);
        }
    }

    return finish_frag_download(ctx, info_dict);
}

}  // namespace ytdlp
