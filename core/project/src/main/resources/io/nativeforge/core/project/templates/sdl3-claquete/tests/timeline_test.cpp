#include "check.h"
#include "samples.h"

using namespace claquete;
using namespace claquete::timeline;

TEST(a_value_without_keyframes_stands_still) {
    Animated value = 0.5f;
    CHECK_EQ(0.5f, value.at(0));
    value.set(kSecond, 0.7f);
    CHECK_EQ(0.7f, value.at(99 * kSecond));
    CHECK(!value.isAnimated());
}

TEST(a_value_moves_through_its_keyframes) {
    Animated value;
    value.addKey({2 * kSecond, 1, Easing::Linear});
    value.addKey({0, 0, Easing::Linear});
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
    value.addKey({0, 0, Easing::Linear});
    value.addKey({4 * kSecond, 8, Easing::Linear});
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
