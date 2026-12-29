// SPDX-License-Identifier: GPL-3.0-or-later
// What a hand does, whether it holds a controller or the headset's cameras see it bare: where it points, its finger tip, two buttons.
// Included by vr_main.cpp, after its vectors.
#pragma once

struct HandIn {
    bool on = false, bare = false, mouse = false;      // on: we know where it is; bare: no controller; mouse: neither
    V3 o, d, tip, poke;                        // the beam, the tip that touches things and its direction; tracked space
    float trig = 0, grip = 0;                  // bare: thumb and index finger, thumb and middle finger
    bool palm = false, menu = false;           // the palm turned to the face; that and a pinch
    V3 joint[XR_HAND_JOINT_COUNT_EXT];
};

// Bare hands. A pinch counts a moment late: so a second hand can join in to grab the room, before the first has clicked on something.
struct BareHand {
    static constexpr Uint32 kLate = 90;
    bool index = false, middle = false, muted = false; Uint32 indexAt = 0, middleAt = 0; bool lateIndex = false, lateMiddle = false; V3 o, d; Uint32 heldAt = 0; bool known = false;
    static bool near_(bool was, float gap) { return gap < (was ? .032f : .019f); }
    // `head`, `right`: of the player. `aim`: Meta's own reading of the hand, or null.
    void read(HandIn &h, const XrHandJointLocationEXT *j, const XrHandTrackingAimStateFB *aim, V3 head, V3 right, bool left, Uint32 now) {
        auto at = [&](int k) { return pos(j[k].pose); }; auto len = [](V3 v) { return std::sqrt(dot(v, v)); };
        for (int k = 0; k < XR_HAND_JOINT_COUNT_EXT; ++k) h.joint[k] = at(k);
        h.on = h.bare = true; h.tip = at(XR_HAND_JOINT_INDEX_TIP_EXT); h.poke = unit(h.tip - at(XR_HAND_JOINT_INDEX_INTERMEDIATE_EXT));
        const V3 palm = at(XR_HAND_JOINT_PALM_EXT), out = rot(j[XR_HAND_JOINT_PALM_EXT].pose.orientation, {0, -1, 0}); const float facing = dot(out, unit(head - palm)); h.palm = facing > (wasPalm ? .5f : .7f); wasPalm = h.palm;
        const V3 thumb = at(XR_HAND_JOINT_THUMB_TIP_EXT); const float gi = len(thumb - h.tip), gm = len(thumb - at(XR_HAND_JOINT_MIDDLE_TIP_EXT)); const bool sys = aim && aim->status & XR_HAND_TRACKING_AIM_SYSTEM_GESTURE_BIT_FB;
        bool i = near_(index, gi), m = near_(middle, gm); if (aim && aim->status & XR_HAND_TRACKING_AIM_COMPUTED_BIT_FB && !sys) { i = aim->status & XR_HAND_TRACKING_AIM_INDEX_PINCHING_BIT_FB; m = aim->status & XR_HAND_TRACKING_AIM_MIDDLE_PINCHING_BIT_FB; }
        if (i && m) { if (index) m = false; else if (middle) i = false; else if (gi <= gm) m = false; else i = false; }      // one at a time: the one that was first, or is closer
        h.menu = left && ((h.palm && near_(menuWas, gi)) || (aim && aim->status & XR_HAND_TRACKING_AIM_MENU_PRESSED_BIT_FB)); menuWas = h.menu; if (h.palm || sys) i = m = false;
        // The beam: Meta's, or from about the shoulder through the root of the index finger. It rests while the fingers close: that moves the hand.
        V3 no, nd; if (aim && aim->status & XR_HAND_TRACKING_AIM_VALID_BIT_FB) { no = pos(aim->aimPose); nd = rot(aim->aimPose.orientation, {0, 0, -1}); }
        else { no = at(XR_HAND_JOINT_INDEX_PROXIMAL_EXT); nd = unit(no - (head + right * (left ? -.15f : .15f) - V3{0, .2f, 0})); if (known) { const float k = std::clamp(.25f + len(nd - d) * 12, 0.f, 1.f); nd = unit(d + (nd - d) * k); no = o + (no - o) * std::max(k, .5f); } }
        const bool closing = !index && !middle && std::min(gi, gm) < .034f; if (!closing) heldAt = 0; else if (!heldAt) heldAt = std::max<Uint32>(now, 1);
        if (!known || !(closing && now - heldAt < 350)) { o = no; d = nd; } known = true; h.o = o; h.d = d;
        auto late = [&](bool is, bool &was, Uint32 &at_, bool &l) { if (is != was) { if (l != was) l = was; was = is; at_ = now; } if (now - at_ >= kLate) l = was; };
        late(i, index, indexAt, lateIndex); late(m, middle, middleAt, lateMiddle); if (!index && !lateIndex) muted = false;
        h.trig = lateIndex && !muted ? 1.f : 0.f; h.grip = lateMiddle ? 1.f : 0.f;
    }
    void lost() { *this = {}; }
private:
    bool wasPalm = false, menuWas = false;
};
