#include "GarageAssets.h"

#include <miniz.h>
#include <pugixml.hpp>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace idle_camera {
namespace {

constexpr std::size_t kMaxXml = 4 * 1024 * 1024;
constexpr unsigned kParseFlags = pugi::parse_default | pugi::parse_comments | pugi::parse_declaration;

bool Fail(std::string* error, const std::string& message) {
    *error = message;
    return false;
}

bool Parse(const std::string& source, pugi::xml_document* doc, std::string* error) {
    if (source.empty() || source.size() > kMaxXml || source.find("<!DOCTYPE") != std::string::npos)
        return Fail(error, "empty, oversized, or DTD-containing XML");
    const auto parsed = doc->load_buffer(source.data(), source.size(), kParseFlags, pugi::encoding_auto);
    if (!parsed) return Fail(error, std::string("invalid XML: ") + parsed.description());
    return true;
}

std::string Serialize(const pugi::xml_document& doc) {
    std::ostringstream stream;
    doc.save(stream, "  ", pugi::format_default, pugi::encoding_utf8);
    return stream.str();
}

std::size_t Count(pugi::xml_node parent, const char* name) {
    std::size_t count = 0;
    for (auto node : parent.children(name)) {
        static_cast<void>(node);
        ++count;
    }
    return count;
}

class Archive {
public:
    ~Archive() {
        if (opened_) mz_zip_reader_end(&zip_);
        if (file_) std::fclose(file_);
    }
    bool Open(const std::wstring& path, std::string* error) {
        if (_wfopen_s(&file_, path.c_str(), L"rb") || !file_)
            return Fail(error, "could not open a required game archive");
        mz_zip_zero_struct(&zip_);
        if (!mz_zip_reader_init_cfile(&zip_, file_, 0, 0))
            return Fail(error, std::string("could not read game archive: ") +
                        mz_zip_get_error_string(mz_zip_get_last_error(&zip_)));
        opened_ = true;
        return true;
    }
    bool Extract(const char* name, std::string* result, std::string* error) {
        const int index = mz_zip_reader_locate_file(&zip_, name, nullptr, MZ_ZIP_FLAG_CASE_SENSITIVE);
        mz_zip_archive_file_stat stat{};
        if (index < 0 || !mz_zip_reader_file_stat(&zip_, static_cast<mz_uint>(index), &stat) ||
            !stat.m_is_supported || stat.m_is_directory || !stat.m_uncomp_size || stat.m_uncomp_size > kMaxXml)
            return Fail(error, std::string("missing, unsupported, or oversized game archive entry: ") + name);
        result->resize(static_cast<std::size_t>(stat.m_uncomp_size));
        if (!mz_zip_reader_extract_to_mem(&zip_, static_cast<mz_uint>(index),
                                          &(*result)[0], result->size(), 0))
            return Fail(error, std::string("could not extract game archive entry: ") + name + " (" +
                        mz_zip_get_error_string(mz_zip_get_last_error(&zip_)) + ")");
        return true;
    }
    bool Close(std::string* error) {
        const bool ended = !opened_ || mz_zip_reader_end(&zip_) != 0;
        opened_ = false;
        const bool closed = !file_ || std::fclose(file_) == 0;
        file_ = nullptr;
        return (ended && closed) || Fail(error, "could not close a game archive");
    }
private:
    FILE* file_ = nullptr;
    mz_zip_archive zip_{};
    bool opened_ = false;
};

} // namespace

bool TransformGarageCinematic(const std::string& source, std::string* result, std::string* error) {
    pugi::xml_document doc;
    if (!Parse(source, &doc, error)) return false;
    auto cinematic = doc.child("Cinematic");
    auto scene = cinematic.child("Scene");
    auto group = scene.child("Group");
    auto timeline = cinematic.child("Timeline");
    if (!cinematic || !group || !timeline || Count(doc, "Cinematic") != 1 ||
        Count(cinematic, "Timeline") != 1 || Count(cinematic, "Scene") != 1 ||
        Count(scene, "Group") != 1)
        return Fail(error, "unexpected garage cinematic structure");
    const std::string groupName = group.attribute("name").value();
    if (groupName != "SceneRoot" || std::strcmp(timeline.attribute("duration").value(), "71.2") != 0)
        return Fail(error, "unexpected garage scene name or duration");
    cinematic.attribute("name").set_value("IdleCameraGarage");
    timeline.attribute("looping").set_value("true");

    std::map<std::string, std::string> allowed;
    int removedObjects = 0;
    for (auto node = group.first_child(); node;) {
        auto next = node.next_sibling();
        if (node.type() == pugi::node_element) {
            const std::string type = node.name();
            if (type != "Camera" && type != "TargetObject" && type != "Director") {
                group.remove_child(node);
                ++removedObjects;
            } else {
                const std::string name = node.attribute("name").value();
                if (name.empty() || !allowed.emplace(name, type).second)
                    return Fail(error, "unnamed or duplicate garage scene object");
                if (type == "Director") {
                    for (auto attr = node.first_attribute(); attr;) {
                        auto following = attr.next_attribute();
                        if (std::strcmp(attr.name(), "name") && std::strcmp(attr.name(), "CurrentCamera"))
                            node.remove_attribute(attr);
                        attr = following;
                    }
                }
            }
        }
        node = next;
    }
    int removedTracks = 0;
    for (auto track = timeline.child("Track"); track;) {
        auto next = track.next_sibling("Track");
        const std::string path = track.attribute("path").value();
        const auto first = path.find('.');
        const auto second = first == std::string::npos ? first : path.find('.', first + 1);
        if (first == std::string::npos || second == std::string::npos ||
            path.find('.', second + 1) != std::string::npos || path.substr(0, first) != groupName)
            return Fail(error, "unexpected garage animation track path");
        const auto object = allowed.find(path.substr(first + 1, second - first - 1));
        if (object == allowed.end() || (object->second == "Director" && path.substr(second + 1) != "CurrentCamera")) {
            timeline.remove_child(track);
            ++removedTracks;
        }
        track = next;
    }
    int retargeted = 0;
    for (auto item : cinematic.select_nodes(".//*[@space]")) {
        auto attr = item.node().attribute("space");
        std::string space = attr.value();
        if (space.rfind("car:ui1:", 0) == 0) {
            std::size_t pos = 0;
            while ((pos = space.find("car:ui1:", pos)) != std::string::npos) {
                space.replace(pos, 8, "car:player1:");
                pos += 12;
            }
            attr.set_value(space.c_str());
            ++retargeted;
        } else if (space.rfind("car:", 0) == 0) {
            return Fail(error, "unexpected garage car binding");
        }
    }
    std::size_t cuts = 0;
    for (auto track : timeline.children("Track")) {
        if (std::strcmp(track.attribute("path").value(), "SceneRoot.ForzaDirector001.CurrentCamera")) continue;
        for (auto cut : track.children("Key")) {
            const auto object = allowed.find(cut.attribute("value").value());
            if (object == allowed.end() || object->second != "Camera")
                return Fail(error, "garage cut refers to a missing camera");
            ++cuts;
        }
    }
    if (cuts != 12 || retargeted != 26 || Count(group, "Camera") != 13 ||
        Count(group, "TargetObject") != 13 || Count(timeline, "Track") != 92 ||
        removedObjects != 2 || removedTracks != 2 ||
        cinematic.select_node(".//CarProxy") || cinematic.select_node(".//AudioEvent"))
        return Fail(error, "garage camera-only validation failed");
    *result = Serialize(doc);
    return true;
}

namespace {

constexpr char kEntity[] = "idlecamera_cinematic";
constexpr std::size_t kBxmlHeaderSize = 13;
constexpr std::size_t kMaxStrings = 65536;

void AppendInteger(std::string& bytes, std::size_t value, std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) {
        bytes.push_back(static_cast<char>(value & 0xFF));
        value >>= 8;
    }
}

class Cursor {
public:
    explicit Cursor(std::string_view bytes) : bytes_(bytes) {}

    std::string_view Take(std::size_t size) {
        if (size > bytes_.size() - offset_) throw std::runtime_error("truncated BXML");
        const auto result = bytes_.substr(offset_, size);
        offset_ += size;
        return result;
    }

    std::size_t Integer(std::size_t width) {
        const auto bytes = Take(width);
        std::size_t value = 0;
        for (std::size_t i = 0; i < width; ++i)
            value |= static_cast<std::size_t>(static_cast<unsigned char>(bytes[i])) << (8 * i);
        return value;
    }

    std::size_t Position() const { return offset_; }
    bool Done() const { return offset_ == bytes_.size(); }

private:
    std::string_view bytes_;
    std::size_t offset_ = 0;
};

class EntityGroup {
public:
    explicit EntityGroup(std::string_view bytes) {
        Cursor file(bytes);
        if (file.Take(5) != std::string_view("BXML\x02", 5))
            throw std::runtime_error("unsupported BXML version");
        const auto count = file.Integer(4);
        const auto tableSize = file.Integer(4);
        if (count > kMaxStrings || count > tableSize / 2)
            throw std::runtime_error("invalid BXML string count");
        width_ = count <= 255 ? 1 : 2;
        table_ = file.Take(tableSize);
        nodes_ = bytes.substr(kBxmlHeaderSize + tableSize);
        Cursor table(table_);
        for (std::size_t i = 0; i < count; ++i)
            strings_.emplace_back(table.Take(table.Integer(2)));
        if (!table.Done()) throw std::runtime_error("invalid BXML string table size");
    }

    std::string AddCamera() {
        if (std::find(strings_.begin(), strings_.end(), kEntity) != strings_.end())
            throw std::runtime_error("freeroam entity file already names an idle camera");

        Cursor root(nodes_);
        if (root.Integer(1) != 1) throw std::runtime_error("invalid BXML root marker");
        const auto flags = root.Integer(1);
        const auto name = ReadName(root);
        if ((flags != 3 && flags != 7) || name != "entity_group")
            throw std::runtime_error("expected a BXML entity group");
        bool trackRoute = false;
        const auto attributes = root.Integer(1);
        for (std::size_t i = 0; i < attributes; ++i) {
            const auto key = ReadName(root);
            const auto value = ReadName(root);
            trackRoute |= key == "id" && value == "track_route";
        }
        if (!trackRoute) throw std::runtime_error("expected the track_route entity group");
        const auto countOffset = root.Position();
        const auto children = flags & 4 ? root.Integer(2) : 0;
        const auto childrenOffset = root.Position();
        for (std::size_t i = 0; i < children; ++i) SkipNode(root, 1);
        if (!root.Done() || children == 65535)
            throw std::runtime_error("invalid BXML entity tree");

        const auto filename = Node("property", {{"id", "FileName"}, {"value", "IdleCamera\\IdleCameraGarage.xml"}});
        const auto grid = Node("property", {{"id", "SetGridIndex"}, {"value", "false"}});
        const auto component = Node("component", {{"type", "CutsceneComponent"}, {"id", "camera"}}, {filename, grid});
        const auto entity = Node("entity", {{"id", kEntity}}, {component});

        std::string result("BXML\x02", 5);
        AppendInteger(result, strings_.size(), 4);
        AppendInteger(result, table_.size() + additions_.size(), 4);
        result += table_;
        result += additions_;
        result += nodes_[0];
        result.push_back(static_cast<char>(flags | 4));
        result += nodes_.substr(2, countOffset - 2);
        AppendInteger(result, children + 1, 2);
        result += nodes_.substr(childrenOffset);
        result += entity;
        return result;
    }

private:
    std::string_view ReadName(Cursor& cursor) const {
        const auto index = cursor.Integer(width_);
        if (index >= strings_.size()) throw std::runtime_error("invalid BXML string index");
        return strings_[index];
    }

    void SkipNode(Cursor& cursor, unsigned depth) const {
        if (depth > 64) throw std::runtime_error("BXML entity tree is too deep");
        const auto flags = cursor.Integer(1);
        if (flags != 1 && flags != 3 && flags != 5 && flags != 7)
            throw std::runtime_error("unexpected BXML node flags");
        ReadName(cursor);
        if (flags & 2) {
            const auto attributes = cursor.Integer(1);
            for (std::size_t i = 0; i < 2 * attributes; ++i) ReadName(cursor);
        }
        if (flags & 4) {
            const auto children = cursor.Integer(2);
            for (std::size_t i = 0; i < children; ++i) SkipNode(cursor, depth + 1);
        }
    }

    void AppendName(std::string& bytes, std::string_view name) {
        const auto found = std::find(strings_.begin(), strings_.end(), name);
        const auto index = static_cast<std::size_t>(found - strings_.begin());
        if (found == strings_.end()) {
            if (index == (width_ == 1 ? 255 : kMaxStrings))
                throw std::runtime_error("additional strings exceed BXML index width");
            strings_.emplace_back(name);
            AppendInteger(additions_, name.size(), 2);
            additions_ += name;
        }
        AppendInteger(bytes, index, width_);
    }

    std::string Node(std::string_view name,
                     std::initializer_list<std::pair<std::string_view, std::string_view>> attributes,
                     std::initializer_list<std::string_view> children = {}) {
        std::string node(1, children.size() ? 7 : 3);
        AppendName(node, name);
        AppendInteger(node, attributes.size(), 1);
        for (const auto& [key, value] : attributes) {
            AppendName(node, key);
            AppendName(node, value);
        }
        if (children.size()) {
            AppendInteger(node, children.size(), 2);
            for (const auto child : children) node += child;
        }
        return node;
    }

    std::size_t width_ = 0;
    std::string_view table_, nodes_;
    std::string additions_;
    std::vector<std::string> strings_;
};

} // namespace

bool PrepareGarageAssets(const wchar_t* mount, GarageAssets& assets, std::string& error) {
    if (!mount || !*mount) return Fail(&error, "game Mount folder unavailable");
    assets = {{
        {"Global/Autoshow/autoshow_cameras_01.xml", "Cinematics/Global/IdleCamera/IdleCameraGarage.xml", {}},
        {"Entities/Australia/entities_offline_freeroam.xml", "EntityModel/Entities/Australia/entities_offline_freeroam.xml", {}},
        {"Entities/Island/entities_offline_freeroam.xml", "EntityModel/Entities/Island/entities_offline_freeroam.xml", {}},
        {"Entities/Mountain/entities_offline_freeroam.xml", "EntityModel/Entities/Mountain/entities_offline_freeroam.xml", {}},
    }};
    const auto media = std::filesystem::path(mount) / "media";
    std::string source;
    Archive cinematics;
    if (!cinematics.Open((media / "Cinematics.zip").wstring(), &error) ||
        !cinematics.Extract(assets.front().entry, &source, &error) ||
        !cinematics.Close(&error) || !TransformGarageCinematic(source, &assets.front().bytes, &error))
        return false;
    Archive entities;
    if (!entities.Open((media / "EntityModel.zip").wstring(), &error)) return false;
    for (std::size_t i = 1; i < assets.size(); ++i) {
        if (!entities.Extract(assets[i].entry, &source, &error)) return false;
        try {
            assets[i].bytes = EntityGroup(source).AddCamera();
        } catch (const std::runtime_error& failure) {
            return Fail(&error, std::string(assets[i].entry) + ": " + failure.what());
        }
    }
    return entities.Close(&error);
}

} // namespace idle_camera
