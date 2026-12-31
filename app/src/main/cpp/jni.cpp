#include <jni.h>
#include <algorithm>
#include <cstring>
#include "host.h"
#include "stage.h"
#include "stage_gl.h"

#define FN(ret, name) extern "C" JNIEXPORT ret JNICALL Java_app_waymark_Native_##name
static Host& H() { return Host::get(); }
static jbyteArray bytes(JNIEnv* e, const std::vector<uint8_t>& v) {
    jbyteArray a = e->NewByteArray(jsize(v.size()));
    if (a) e->SetByteArrayRegion(a, 0, jsize(v.size()), reinterpret_cast<const jbyte*>(v.data()));
    return a;
}
static std::vector<uint8_t> vec(JNIEnv* e, jbyteArray a) {
    std::vector<uint8_t> v(size_t(e->GetArrayLength(a)));
    e->GetByteArrayRegion(a, 0, jsize(v.size()), reinterpret_cast<jbyte*>(v.data()));
    return v;
}

FN(jstring, load)(JNIEnv* e, jclass, jstring core, jbyteArray rom) {
    const char* p = e->GetStringUTFChars(core, nullptr);
    std::string err;
    bool ok = H().openCore(p, err);
    e->ReleaseStringUTFChars(core, p);
    if (ok) { auto v = vec(e, rom); ok = H().loadGame(v.data(), v.size(), err); }
    return ok ? nullptr : e->NewStringUTF(err.c_str());
}
// Runs one frame. Copies the picture into `out` and returns width << 16 | height.
FN(jint, run)(JNIEnv* e, jclass, jint pad, jobject out) {
    H().run(uint32_t(pad));
    auto* d = static_cast<uint8_t*>(e->GetDirectBufferAddress(out));
    jlong cap = e->GetDirectBufferCapacity(out);
    size_t n = H().picture.size() * 2;
    if (!d || !n || jlong(n) > cap) return 0;
    std::memcpy(d, H().picture.data(), n);
    return H().width << 16 | H().height;
}
FN(jint, sound)(JNIEnv* e, jclass, jshortArray out) {
    jsize n = std::min(jsize(H().sound.size()), e->GetArrayLength(out));
    e->SetShortArrayRegion(out, 0, n, H().sound.data());
    return n;
}
FN(jdouble, sampleRate)(JNIEnv*, jclass) { return H().sampleRate(); }
FN(jbyteArray, saveState)(JNIEnv* e, jclass) { return bytes(e, H().saveState()); }
FN(jboolean, loadState)(JNIEnv* e, jclass, jbyteArray a) { auto v = vec(e, a); return H().loadState(v.data(), v.size()); }
FN(void, remember)(JNIEnv*, jclass) { H().remember(); }
FN(void, forget)(JNIEnv*, jclass) { H().forget(); }
FN(jdouble, fps)(JNIEnv*, jclass) { return H().fps(); }
FN(jboolean, back)(JNIEnv*, jclass) { return H().back(); }
FN(jbyteArray, sram)(JNIEnv* e, jclass) { return bytes(e, H().sram()); }
FN(void, setSram)(JNIEnv* e, jclass, jbyteArray a) { auto v = vec(e, a); H().setSram(v.data(), v.size()); }
FN(void, reset)(JNIEnv*, jclass) { H().resetGame(); }
FN(void, unload)(JNIEnv*, jclass) { H().unload(); }

FN(jboolean, supported)(JNIEnv*, jclass) { return H().supported(); }
FN(void, settings)(JNIEnv*, jclass, jboolean gauge, jboolean second, jint exp, jboolean story, jboolean side) {
    auto& s = H().game().settings;
    s.fullGauge = gauge; s.second = second; s.expMultiplier = exp; s.story = story; s.side = side;
}
FN(jboolean, addGold)(JNIEnv*, jclass, jint n) { auto* r = H().wram(); return r && H().game().addGold(r, n); }
FN(jboolean, addExp)(JNIEnv*, jclass, jint n) { auto* r = H().wram(); return r && H().game().addExp(r, n); }
FN(jstring, status)(JNIEnv* e, jclass) { return e->NewStringUTF(H().game().status().c_str()); }
FN(jstring, debug)(JNIEnv* e, jclass) { auto* r = H().wram(); return e->NewStringUTF(r ? H().game().debugInfo(r).c_str() : ""); }
FN(jstring, gameName)(JNIEnv* e, jclass) { return e->NewStringUTF(H().game().name()); }
FN(jstring, gaugeName)(JNIEnv* e, jclass) { return e->NewStringUTF(H().game().gaugeName()); }
FN(jstring, expNote)(JNIEnv* e, jclass) { return e->NewStringUTF(H().game().expNote()); }
FN(jstring, secondName)(JNIEnv* e, jclass) { return e->NewStringUTF(H().game().secondName()); }
FN(jstring, moneyName)(JNIEnv* e, jclass) { return e->NewStringUTF(H().game().moneyName()); }
FN(jstring, moneyAmounts)(JNIEnv* e, jclass) { return e->NewStringUTF(H().game().moneyAmounts()); }
FN(jboolean, hasExp)(JNIEnv*, jclass) { return H().game().hasExp(); }
FN(jint, step)(JNIEnv*, jclass) { return H().game().beat(); }
FN(jint, stepCount)(JNIEnv*, jclass) { return H().game().beatCount(); }
FN(jstring, stepTitle)(JNIEnv* e, jclass, jint i) { return e->NewStringUTF(H().game().beatTitle(i).c_str()); }
FN(void, setStep)(JNIEnv*, jclass, jint i) {
    H().game().setBeat(i);
    if (i < 0) if (auto* r = H().wram()) H().game().refreshBeat(r);
}
FN(jboolean, pin)(JNIEnv*, jclass) { auto* r = H().wram(); return r && H().game().pinHere(r); }
FN(void, clearPin)(JNIEnv*, jclass) { H().game().clearPin(); }
FN(jstring, pins)(JNIEnv* e, jclass) { return e->NewStringUTF(H().game().pins().c_str()); }
FN(void, loadPins)(JNIEnv* e, jclass, jstring s) {
    const char* p = e->GetStringUTFChars(s, nullptr);
    H().game().loadPins(p);
    e->ReleaseStringUTFChars(s, p);
}

// ---- the 3D mod ----
FN(jboolean, stageKnown)(JNIEnv*, jclass) { return H().supported() && H().game().stage() != nullptr; }
FN(void, stage)(JNIEnv*, jclass, jboolean on) { Stage::get().wanted = on; if (!on) Stage::get().reset(); }
FN(jstring, stageWhy)(JNIEnv* e, jclass) { return e->NewStringUTF(Stage::get().why()); }
FN(jlong, spot)(JNIEnv*, jclass) { return jlong(Stage::get().spot()); }
FN(jbyteArray, scene)(JNIEnv* e, jclass) { return bytes(e, H().scene()); }
// These two run on the drawing thread.
FN(jstring, stageTrouble)(JNIEnv* e, jclass) { return e->NewStringUTF(StageGl::state().c_str()); }
FN(void, stageLost)(JNIEnv*, jclass) { StageGl::get().lost(); }
FN(jboolean, stageDraw)(JNIEnv*, jclass, jint w, jint h, jfloat yaw, jfloat pitch, jfloat zoom, jboolean blur, jboolean flair, jboolean poly) {
    StageLook k; k.yaw = yaw; k.pitch = pitch; k.zoom = zoom; k.blur = blur; k.flair = flair; k.poly = poly;
    return StageGl::get().draw(w, h, k);
}
