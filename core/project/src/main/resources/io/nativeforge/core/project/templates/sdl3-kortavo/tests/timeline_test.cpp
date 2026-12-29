#include <cmath>
#include <set>
#include <utility>

#include "check.h"
#include "samples.h"
#include "timeline/properties.h"

using namespace kortavo;
using namespace kortavo::timeline;

TEST(a_value_without_keyframes_stands_still) {
    Animated value = 0.5f;
    CHECK_EQ(0.5f, value.at(0));
    value.set(kSecond, 0.7f);
    CHECK_EQ(0.7f, value.at(99 * kSecond));
    CHECK(!value.isAnimated());
}

TEST(a_value_moves_through_its_keyframes) {
    Animated value;
    value.addKey({2 * kSecond, 1, easingNamed("linear")});
    value.addKey({0, 0, easingNamed("linear")});
    CHECK_EQ(0.5f, value.at(kSecond));
    CHECK_EQ(1.0f, value.at(5 * kSecond));
    // Moving a slider on a keyframe changes that keyframe, elsewhere it makes one.
    value.set(2 * kSecond + 1000, 3);
    CHECK_EQ(size_t{2}, value.keys().size());
    value.set(kSecond, 9);
    CHECK_EQ(size_t{3}, value.keys().size());
}

TEST(cutting_an_animation_keeps_the_value_at_the_cut) {
    Animated value;
    value.addKey({0, 0, easingNamed("linear")});
    value.addKey({4 * kSecond, 8, easingNamed("linear")});
    const Animated left = value.until(kSecond), right = value.from(kSecond);
    CHECK_EQ(2.0f, left.at(kSecond));
    CHECK_EQ(2.0f, right.at(0));
    CHECK_EQ(8.0f, right.at(3 * kSecond));
}

TEST(a_clip_knows_where_it_is_in_its_file) {
    MediaContent media;
    media.sourceStart = 2 * kSecond;
    media.speed = 2;
    CHECK_EQ(8 * kSecond, sourceTimeAt(media, 3 * kSecond));
    media.frozen = true;
    CHECK_EQ(2 * kSecond, sourceTimeAt(media, 3 * kSecond));
}

TEST(easings_begin_and_end_where_the_keyframes_are) {
    std::set<std::string_view> ids;
    for (const EasingEntry& entry : easings()) {
        CHECK(ids.insert(entry.id).second);
        CHECK(std::fabs(entry.easing.at(0)) < 0.001f);
        CHECK(std::fabs(entry.easing.at(1) - 1) < 0.001f);
        CHECK(easingNamed(entry.id) == entry.easing);
    }
    CHECK(easingNamed("over").at(0.7f) > 1);  // it goes past the goal and comes back
    CHECK_EQ(0.0f, easingNamed("hold").at(0.99f));
}

TEST(a_keyframe_moves_but_not_over_its_neighbours) {
    Animated value;
    for (const int second : {0, 1, 3}) value.addKey({second * kSecond, static_cast<float>(second), {}});
    CHECK_EQ(2 * kSecond, value.moveKey(kSecond, 2 * kSecond));
    CHECK(value.moveKey(2 * kSecond, 9 * kSecond) < 3 * kSecond);
    CHECK_EQ(size_t{3}, value.keys().size());
    CHECK_EQ(1.0f, value.keys()[1].value);
}

TEST(an_easing_belongs_to_the_way_between_two_keyframes) {
    Animated value;
    value.addKey({kSecond, 0, {}});
    value.addKey({3 * kSecond, 1, {}});
    CHECK(value.segmentAt(0) == nullptr && value.segmentAt(4 * kSecond) == nullptr);
    value.setEasing(2 * kSecond, easingNamed("hold"));
    CHECK_EQ(0.0f, value.at(3 * kSecond - 1000));
    CHECK_EQ(kSecond, value.before(2 * kSecond)->at);
    CHECK_EQ(3 * kSecond, value.after(2 * kSecond)->at);
    CHECK(value.after(3 * kSecond) == nullptr);
}

TEST(every_number_that_moves_is_in_the_table_once) {
    std::set<std::string_view> ids;
    Clip clip;
    clip.content = ShapeContent{};
    std::set<const Animated*> found;
    for (const Property& entry : properties()) {
        CHECK(ids.insert(entry.id).second);
        CHECK(entry.from < entry.to && entry.neutral >= entry.from && entry.neutral <= entry.to);
        if (const Animated* value = entry.of(std::as_const(clip))) CHECK(found.insert(value).second);
        CHECK(&property(entry.id) == &entry);
    }
    CHECK(found.contains(&clip.as<ShapeContent>()->trimTo));
}
