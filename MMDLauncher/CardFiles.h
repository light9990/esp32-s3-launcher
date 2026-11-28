#pragma once

#include <cstdio>
#include <cstdint>
#include <functional>
#include <string>

namespace card {
using Path = std::string;
struct Result {
    int code = 200;
    std::string message;
    explicit operator bool() const { return code == 200; }
};
struct Entry {
    Path name;
    bool directory;
    uint64_t size;
};
using Visitor = std::function<bool(const Entry&)>;
using TrashVisitor = std::function<bool(const Path&, const Entry&)>;
Path join(const Path& dir, const Path& name);
Path parent(const Path& path);
Path leaf(const Path& path);
bool userPath(const Path& path, bool rootAllowed = false);
Result list(const Path& path, const Visitor& visit);
Result listTrash(const TrashVisitor& visit);
Result folder(const Path& path);
Result readFile(const Path& path, FILE*& file, uint64_t& size);
Result putStart(const Path& target, bool replace, Path& stage, FILE*& file);
Result putFinish(const Path& stage, const Path& target, bool replace);
void discardFile(const Path& stage);
Result transfer(const Path& from, const Path& to, bool move, bool replace);
Result trash(const Path& path);
Result restore(const Path& id, const Path& newName);
Result emptyTrash();
}
