#ifndef PPE_RULES_HPP
#define PPE_RULES_HPP

// Pure PPE rule evaluation: no GStreamer, DeepStream or Azure types.
// Everything here works on plain values so it can be unit-tested on any host.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ppe {

// Persons below this confidence (in percent) are ignored by the rules.
const float kMinPersonConfidencePct = 15.0f;

struct Box {
    int left;
    int top;
    int right;
    int bottom;
};

// A detected accessory (component 2 = helmet, component 3 = sleeves).
struct Accessory {
    int component_id;
    int class_id;
    float confidence_pct;
    Box box;
};

// A detected operator (component 1, class 0).
struct Person {
    uint64_t track_id;
    Box box;
    float confidence_pct;
};

// One (person, accessory) match that produced a rule code.
// Indices refer to the vectors passed to match_events().
struct Event {
    size_t person_index;
    size_t accessory_index;
    int rule_code;
};

// Local rule code (1..4) plus the console message. Code 0 means "no rule".
struct Rule {
    int code;
    const char* message;
};

// Written as the negation of "<" so NaN passes, exactly like the original `if (conf < 15) continue;`.
inline bool person_passes_threshold(float confidence_pct) {
    return !(confidence_pct < kMinPersonConfidencePct);
}

// Inclusive overlap test: boxes that only touch on an edge count as intersecting.
inline bool intersects(const Box& person, const Box& accessory) {
    int x_left = std::max(person.left, accessory.left);
    int y_top = std::max(person.top, accessory.top);
    int x_right = std::min(person.right, accessory.right);
    int y_bottom = std::min(person.bottom, accessory.bottom);
    return (x_right >= x_left && y_bottom >= y_top);
}

// Maps (component, class) of an accessory to a local rule code and message.
inline Rule rule_for(int component_id, int class_id) {
    Rule r = {0, ""};
    if (component_id == 2) {            // helmet
        if (class_id == 0) { r.code = 1; r.message = "PERSONA CON CASCO"; }
        else if (class_id == 1) { r.code = 2; r.message = "PERSONA SIN CASCO"; }
    } else if (component_id == 3) {     // sleeves
        if (class_id == 0) { r.code = 4; r.message = "PERSONA CON MANGAS LARGAS"; }
        else if (class_id == 1) { r.code = 3; r.message = "PERSONA CON MANGAS CORTAS"; }
    }
    return r;
}

// Cloud telemetry code for a local rule code (1..4). Other values return 0.
inline int cloud_code(int rule_code) {
    switch (rule_code) {
        case 1: return 20;
        case 2: return 10;
        case 3: return 11;
        case 4: return 21;
        default: return 0;
    }
}

// Debug-only rule codes: compliant events (1 = helmet on, 4 = long sleeves), cloud codes 20 and 21.
// They are logged only when DEBUG=true and never reach cooldown, buzzer, snapshot or Azure.
inline bool is_debug_only(int rule_code) {
    return rule_code == 1 || rule_code == 4;
}

// Every (person, accessory) pair that intersects and maps to a rule code 1..4.
// Order: persons in input order, then accessories in input order.
// Persons below kMinPersonConfidencePct produce no events.
inline std::vector<Event> match_events(const std::vector<Person>& persons,
                                       const std::vector<Accessory>& accessories) {
    std::vector<Event> events;
    for (size_t p = 0; p < persons.size(); ++p) {
        const Person& person = persons[p];
        if (!person_passes_threshold(person.confidence_pct)) continue;

        for (size_t a = 0; a < accessories.size(); ++a) {
            const Accessory& acc = accessories[a];
            if (!intersects(person.box, acc.box)) continue;

            int code = rule_for(acc.component_id, acc.class_id).code;
            if (code >= 1 && code <= 4) {
                Event ev = {p, a, code};
                events.push_back(ev);
            }
        }
    }
    return events;
}

}  // namespace ppe

#endif  // PPE_RULES_HPP
