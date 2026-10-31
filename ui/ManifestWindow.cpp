#include "ManifestWindow.h"
#include <imgui.h>
#include <fstream>
#include <sstream>
#include <vector>
#include <cstring>
#include <cmath>
#include <windows.h>

namespace {
    std::string executableDir() {
        // Use a growable buffer: GetModuleFileNameW with a fixed MAX_PATH buffer
        // silently truncates long install paths (L39).
        std::wstring path;
        DWORD size = 1;
        for (;;) {
            path.resize(size);
            DWORD n = GetModuleFileNameW(nullptr, path.data(), path.size());
            if (n == 0) { path.clear(); break; }               // failure
            if (n + 1 < path.size()) { path.resize(n); break; } // fits
            size = path.size() * 2;                            // truncated: grow
        }
        auto slash = path.find_last_of(L'\\');
        if (slash != std::wstring::npos)
            path.resize(slash);
        int len = WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, nullptr, 0, nullptr, nullptr);
        std::string out((len > 1 ? len - 1 : 0), '\0');
        WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, out.data(), len, nullptr, nullptr);
        return out;
    }

    std::string loadTextFile(const char* path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return {};
        std::ostringstream ss;
        ss << f.rdbuf();
        return ss.str();
    }
}

bool ManifestWindow::loadContent() {
    std::string dir = executableDir();
    std::string primary = dir + "\\manifest.md";
    std::string content = loadTextFile(primary.c_str());
    if (content.empty()) {
        content = loadTextFile("manifest.md");
    }
    if (content.empty()) {
        loadFailed_ = true;
        loaded_ = false;
        return false;
    }
    content_ = std::move(content);
    buffer_.clear();
    loaded_ = true;
    loadFailed_ = false;
    return true;
}

void ManifestWindow::wrapToWidth(float width) {
    if (width < 40.0f) width = 40.0f;
    ImFont* font = ImGui::GetIO().FontDefault;
    if (!font || content_.empty()) return;

    const float scale = ImGui::GetFontSize() / font->FontSize;
    std::string out;
    out.reserve(content_.size() + content_.size() / 8);

    const char* text = content_.data();
    const char* end = text + content_.size();
    const char* lineStart = text;
    while (lineStart < end) {
        const char* nl = static_cast<const char*>(memchr(lineStart, '\n', (size_t)(end - lineStart)));
        const char* lineEnd = nl ? nl : end;

        bool wroteChunk = false;
        const char* s = lineStart;
        while (s < lineEnd) {
            const char* cut = font->CalcWordWrapPositionA(scale, s, lineEnd, width);
            if (cut <= s) cut = s + 1; // safety: always make progress
            out.append(s, cut);
            out += '\n';
            wroteChunk = true;
            s = cut;
        }
        if (!wroteChunk) {
            out += '\n'; // preserve empty lines
        }

        if (nl) lineStart = nl + 1;
        else break;
    }

    buffer_.assign(out.begin(), out.end());
    buffer_.push_back('\0');
}

void ManifestWindow::render(bool& open) {
    if (!open) return;

    ImGui::SetNextWindowSize(ImVec2(720, 560), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(420, 320), ImVec2(1600, 1000));
    if (!ImGui::Begin("Manifiesto del Proyecto", &open)) {
        ImGui::End();
        return;
    }

    // Load content each time the window is opened, so the manifest can be
    // updated without recompiling (and without restarting the app).
    if (open && !wasOpen_) {
        loadContent();
    }
    wasOpen_ = open;

    // Ample margins around the text area.
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 24.0f);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 12.0f);
    float availW = ImGui::GetContentRegionAvail().x - 48.0f;

    if (loadFailed_ || !loaded_) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.8f, 0.6f, 0.5f, 1.0f));
        ImGui::TextWrapped("No se ha podido cargar el manifiesto.");
        ImGui::PopStyleColor();
        ImGui::TextWrapped("Aseg\u00FArate de que el archivo manifest.md se encuentra junto al ejecutable.");
    } else {
        // Re-wrap when the available width changes (e.g. window resized).
        float wrapWidth = availW - 48.0f;
        if (fabsf(wrapWidth - lastWrapWidth_) > 1.0f) {
            wrapToWidth(wrapWidth);
            lastWrapWidth_ = wrapWidth;
        }

        // Scrollable, selectable text area with a comfortable font.
        ImGui::PushFont(ImGui::GetIO().FontDefault);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 16.0f));
        if (ImGui::BeginChild("##manifestScroll", ImVec2(availW, 0), true)) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.90f, 0.90f, 0.92f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
            ImGui::InputTextMultiline("##manifestText", buffer_.data(),
                                      buffer_.size(),
                                      ImVec2(-1.0f, -1.0f),
                                      ImGuiInputTextFlags_ReadOnly |
                                      ImGuiInputTextFlags_NoUndoRedo);
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(2);
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopFont();
    }

    // Footer buttons.
    ImGui::Separator();
    float buttonSpacing = 8.0f;
    ImGui::SetCursorPosX(24.0f);
    if (loaded_) {
        if (ImGui::Button("Copiar al portapapeles")) {
            ImGui::SetClipboardText(content_.c_str());
        }
        ImGui::SameLine(0.0f, buttonSpacing);
    }
    if (ImGui::Button("Cerrar")) {
        open = false;
    }

    ImGui::End();
}
