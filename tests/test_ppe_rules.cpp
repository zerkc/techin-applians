// Host-side tests for src/ppe_rules.hpp. No DeepStream or GStreamer dependencies.
//
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -o /tmp/test_ppe_rules tests/test_ppe_rules.cpp && /tmp/test_ppe_rules
//
// Do not compile with -DNDEBUG: the asserts below would be compiled out.

#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "../src/ppe_rules.hpp"

using namespace ppe;

static Box box(int left, int top, int right, int bottom) {
    Box b;
    b.left = left;
    b.top = top;
    b.right = right;
    b.bottom = bottom;
    return b;
}

static Accessory accessory(int component_id, int class_id, Box b) {
    Accessory a;
    a.component_id = component_id;
    a.class_id = class_id;
    a.confidence_pct = 90.0f;
    a.box = b;
    return a;
}

static Person person(uint64_t track_id, Box b, float confidence_pct = 90.0f) {
    Person p;
    p.track_id = track_id;
    p.box = b;
    p.confidence_pct = confidence_pct;
    return p;
}

static void test_rule_for_maps_helmet_and_sleeves() {
    Rule r = rule_for(2, 0);
    assert(r.code == 1 && std::strcmp(r.message, "PERSONA CON CASCO") == 0);
    r = rule_for(2, 1);
    assert(r.code == 2 && std::strcmp(r.message, "PERSONA SIN CASCO") == 0);
    r = rule_for(3, 0);
    assert(r.code == 4 && std::strcmp(r.message, "PERSONA CON MANGAS LARGAS") == 0);
    r = rule_for(3, 1);
    assert(r.code == 3 && std::strcmp(r.message, "PERSONA CON MANGAS CORTAS") == 0);
}

static void test_rule_for_unmapped_pairs_have_no_code() {
    assert(rule_for(2, 2).code == 0);
    assert(rule_for(3, 7).code == 0);
    assert(rule_for(1, 0).code == 0);   // person component is not an accessory
    assert(rule_for(4, 0).code == 0);
}

static void test_cloud_code_mapping() {
    assert(cloud_code(1) == 20);
    assert(cloud_code(2) == 10);
    assert(cloud_code(3) == 11);
    assert(cloud_code(4) == 21);
}

static void test_person_confidence_threshold_boundary() {
    assert(person_passes_threshold(14.99f) == false);
    assert(person_passes_threshold(15.0f) == true);
    assert(person_passes_threshold(99.0f) == true);
}

static void test_intersects_overlap_and_disjoint() {
    assert(intersects(box(0, 0, 100, 100), box(50, 50, 150, 150)) == true);
    assert(intersects(box(0, 0, 100, 100), box(20, 20, 30, 30)) == true);    // contained
    assert(intersects(box(0, 0, 100, 100), box(200, 0, 300, 100)) == false); // disjoint horizontally
    assert(intersects(box(0, 0, 100, 100), box(0, 200, 100, 300)) == false); // disjoint vertically
}

static void test_intersects_is_inclusive_at_edges() {
    assert(intersects(box(0, 0, 100, 100), box(100, 0, 200, 100)) == true);  // shares right/left edge
    assert(intersects(box(0, 0, 100, 100), box(0, 100, 100, 200)) == true);  // shares bottom/top edge
    assert(intersects(box(0, 0, 100, 100), box(101, 0, 200, 100)) == false); // one pixel gap
}

static void test_empty_inputs_produce_no_events() {
    std::vector<Person> persons;
    std::vector<Accessory> accessories;
    assert(match_events(persons, accessories).empty());

    persons.push_back(person(1, box(0, 0, 100, 100)));
    assert(match_events(persons, accessories).empty());

    persons.clear();
    accessories.push_back(accessory(2, 0, box(0, 0, 100, 100)));
    assert(match_events(persons, accessories).empty());
}

static void test_single_match_emits_one_event() {
    std::vector<Person> persons = {person(7, box(0, 0, 100, 200))};
    std::vector<Accessory> accessories = {accessory(2, 0, box(10, 10, 50, 50))};
    std::vector<Event> ev = match_events(persons, accessories);
    assert(ev.size() == 1);
    assert(ev[0].person_index == 0 && ev[0].accessory_index == 0 && ev[0].rule_code == 1);
}

static void test_person_below_threshold_is_skipped() {
    std::vector<Accessory> accessories = {accessory(2, 1, box(10, 10, 50, 50))};
    std::vector<Person> low = {person(1, box(0, 0, 100, 200), 14.99f)};
    assert(match_events(low, accessories).empty());

    std::vector<Person> edge = {person(1, box(0, 0, 100, 200), 15.0f)};
    std::vector<Event> ev = match_events(edge, accessories);
    assert(ev.size() == 1 && ev[0].rule_code == 2);
}

static void test_non_matching_boxes_and_unmapped_accessories_emit_nothing() {
    std::vector<Person> persons = {person(1, box(0, 0, 100, 200))};
    std::vector<Accessory> far = {accessory(2, 0, box(500, 500, 600, 600))};
    assert(match_events(persons, far).empty());

    std::vector<Accessory> unmapped = {accessory(2, 5, box(10, 10, 50, 50))};
    assert(match_events(persons, unmapped).empty());
}

static void test_one_person_with_several_accessories_keeps_accessory_order() {
    std::vector<Person> persons = {person(1, box(0, 0, 200, 300))};
    std::vector<Accessory> accessories = {
        accessory(3, 1, box(10, 10, 50, 50)),   // sleeves short -> 3
        accessory(2, 0, box(10, 60, 50, 90)),   // helmet ok -> 1
        accessory(9, 0, box(10, 100, 50, 120)), // unknown component, skipped
        accessory(3, 0, box(10, 130, 50, 150)), // sleeves long -> 4
    };
    std::vector<Event> ev = match_events(persons, accessories);
    assert(ev.size() == 3);
    assert(ev[0].person_index == 0 && ev[0].accessory_index == 0 && ev[0].rule_code == 3);
    assert(ev[1].person_index == 0 && ev[1].accessory_index == 1 && ev[1].rule_code == 1);
    assert(ev[2].person_index == 0 && ev[2].accessory_index == 3 && ev[2].rule_code == 4);
}

static void test_several_persons_keep_person_order_first() {
    std::vector<Person> persons = {
        person(10, box(0, 0, 100, 100)),
        person(11, box(500, 0, 600, 100)),
    };
    std::vector<Accessory> accessories = {
        accessory(2, 0, box(520, 10, 560, 40)),  // matches person 1 only
        accessory(2, 1, box(10, 10, 40, 40)),    // matches person 0 only
    };
    std::vector<Event> ev = match_events(persons, accessories);
    assert(ev.size() == 2);
    assert(ev[0].person_index == 0 && ev[0].accessory_index == 1 && ev[0].rule_code == 2);
    assert(ev[1].person_index == 1 && ev[1].accessory_index == 0 && ev[1].rule_code == 1);
}

static void test_same_accessory_matches_several_persons() {
    std::vector<Person> persons = {
        person(1, box(0, 0, 100, 100)),
        person(2, box(50, 0, 150, 100)),
    };
    std::vector<Accessory> accessories = {accessory(3, 0, box(60, 10, 90, 40))};
    std::vector<Event> ev = match_events(persons, accessories);
    assert(ev.size() == 2);
    assert(ev[0].person_index == 0 && ev[0].accessory_index == 0 && ev[0].rule_code == 4);
    assert(ev[1].person_index == 1 && ev[1].accessory_index == 0 && ev[1].rule_code == 4);
}

static void test_is_debug_only_rule_codes() {
    assert(is_debug_only(1) == true);   // PERSONA CON CASCO (cloud 20): compliant, debug only
    assert(is_debug_only(4) == true);   // PERSONA CON MANGAS LARGAS (cloud 21): compliant, debug only
    assert(is_debug_only(2) == false);  // PERSONA SIN CASCO (cloud 10): infraction
    assert(is_debug_only(3) == false);  // PERSONA CON MANGAS CORTAS (cloud 11): infraction
    assert(is_debug_only(0) == false);  // no rule
    assert(is_debug_only(5) == false);  // outside 1..4
}

static void test_debug_only_matches_cloud_codes_20_and_21() {
    // Every local rule code is debug-only exactly when its cloud code is 20 or 21.
    for (int rule_code = 1; rule_code <= 4; ++rule_code) {
        int cloud = cloud_code(rule_code);
        bool debug_only_cloud = (cloud == 20 || cloud == 21);
        assert(is_debug_only(rule_code) == debug_only_cloud);
    }
    assert(cloud_code(1) == 20 && is_debug_only(1));
    assert(cloud_code(4) == 21 && is_debug_only(4));
    assert(cloud_code(2) == 10 && !is_debug_only(2));
    assert(cloud_code(3) == 11 && !is_debug_only(3));
}

int main() {
    test_rule_for_maps_helmet_and_sleeves();
    test_rule_for_unmapped_pairs_have_no_code();
    test_cloud_code_mapping();
    test_person_confidence_threshold_boundary();
    test_intersects_overlap_and_disjoint();
    test_intersects_is_inclusive_at_edges();
    test_empty_inputs_produce_no_events();
    test_single_match_emits_one_event();
    test_person_below_threshold_is_skipped();
    test_non_matching_boxes_and_unmapped_accessories_emit_nothing();
    test_one_person_with_several_accessories_keeps_accessory_order();
    test_several_persons_keep_person_order_first();
    test_same_accessory_matches_several_persons();
    test_is_debug_only_rule_codes();
    test_debug_only_matches_cloud_codes_20_and_21();
    std::printf("test_ppe_rules: all tests passed\n");
    return 0;
}
