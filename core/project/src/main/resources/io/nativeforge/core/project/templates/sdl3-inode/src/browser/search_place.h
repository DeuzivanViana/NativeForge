#pragma once

#include "browser/place.h"

namespace inode::browser {

// What a search found. Refreshing drops the results that are gone, but does not search again.
class SearchPlace final : public Place {
public:
    SearchPlace(std::string folder, std::string words, std::vector<std::string> found, PlacePtr from)
        : folder_(std::move(folder)), words_(std::move(words)), found_(std::move(found)), from_(std::move(from)) {}

    Kind kind() const override { return Kind::Search; }
    std::string path() const override { return "\"" + words_ + "\" in " + folder_; }
    std::string title() const override { return "\"" + words_ + "\""; }
    Listing list(const ListOptions& options) const override;
    PlacePtr enter(const Row& row) const override;
    Exit parent() const override { return {from_, {}}; }
    std::string realPath(const Row& row) const override { return row.id; }
    Facts describe(const Row& row) const override;

private:
    std::string folder_, words_;
    std::vector<std::string> found_;
    PlacePtr from_;
};

}  // namespace inode::browser
