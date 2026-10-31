#pragma once
#include <string>
#include <vector>

class ManifestWindow {
public:
    void render(bool& open);

private:
    bool loadContent();
    void wrapToWidth(float width);
    std::string content_;
    std::vector<char> buffer_;
    bool loaded_ = false;
    bool loadFailed_ = false;
    bool wasOpen_ = false;
    float lastWrapWidth_ = 0.0f;
};
