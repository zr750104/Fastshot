// 全画面オーバーレイ（範囲選択のみ。編集は Editor が受け持つ）
#pragma once
#include "common.h"
#include "capture.h"
#include "config.h"
#include <functional>

class Overlay {
public:
    // 選択のしかた。ホットキーからは常に Rect で始める。
    enum class Mode { Rect, Free };

    // 範囲が確定したとき。ビットマップの所有権は呼び出し先へ渡る。
    std::function<void(HBITMAP, int, int)> onSelected;
    // Esc などで中止したとき
    std::function<void()> onCancelled;

    bool Create(HINSTANCE inst, Config* cfg);
    void Destroy();

    void Begin(Mode mode = Mode::Rect);   // ホットキーから呼ばれる入口

    HWND Hwnd()    const { return hwnd_; }
    bool Visible() const { return visible_; }

private:
    enum class Phase { Select, Dragging };

    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT, WPARAM, LPARAM);

    void Hide(bool notifyCancel);
    void PrepareDCs();
    void ReleaseDCs();

    void OnPaint();
    void Render(HDC dc, const RECT& clip);
    void DrawHint(HDC dc);
    void DrawSelectionFrame(HDC dc);
    void DrawSizeLabel(HDC dc);
    void DrawFreePath(HDC dc);

    void Commit();
    void CommitFree();
    RECT PathBounds() const;
    void InvalidateSel(const RECT& oldSel, const RECT& newSel);

    HINSTANCE inst_    = nullptr;
    HWND      hwnd_    = nullptr;
    Config*   cfg_     = nullptr;
    bool      visible_ = false;

    Capture cap_;
    HDC     shotDC_ = nullptr;
    HDC     dimDC_  = nullptr;
    HDC     backDC_ = nullptr;
    HBITMAP backBmp_ = nullptr;
    HGDIOBJ shotOld_ = nullptr, dimOld_ = nullptr, backOld_ = nullptr;

    Phase phase_  = Phase::Select;
    Mode  mode_   = Mode::Rect;
    POINT anchor_ = {};
    RECT  sel_    = {};
    bool  hasSel_ = false;

    std::vector<POINT> path_;   // フリーハンドの軌跡

    void UpdateCrosshair();   // モニタの DPI に合わせて十字カーソルを作り直す

    HFONT   uiFont_    = nullptr;
    HCURSOR curCross_  = nullptr;
    int     crossSize_ = 0;
};
