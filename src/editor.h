// 編集ウィンドウ（通常のウィンドウ。複数同時に開ける）
#pragma once
#include "common.h"
#include "capture.h"
#include "config.h"
#include "annot.h"
#include <functional>

// ツールバーの項目（ツールボタンと色見本の両方を表す）
struct EBtn {
    int      id     = 0;
    RECT     rc     = {};
    bool     swatch = false;               // true なら色見本
    COLORREF color  = RGB(0, 0, 0);
};

class Editor {
public:
    ~Editor();

    // 「New」ボタン。呼び出し側でこのウィンドウを隠して再キャプチャする。
    std::function<void(Editor*)> onNewCapture;
    // ウィンドウが閉じられたとき（インスタンスの後片付けは呼び出し側で行う）
    std::function<void(Editor*)> onClosed;
    // 閉じる際の自動保存を通知する
    std::function<void(const std::wstring& path)> onAutoSaved;

    bool Create(HINSTANCE inst, Config* cfg);
    void Destroy();

    // 画像の所有権を受け取って編集ウィンドウを開く
    void Open(HBITMAP img, int w, int h);

    HWND Hwnd()    const { return hwnd_; }
    bool Visible() const { return hwnd_ && IsWindowVisible(hwnd_); }
    void Hide();
    void Reshow();

private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK EditProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    void Layout();
    void LayoutCore();
    void UpdateScrollBars();
    void SetScroll(int x, int y);
    void EnsureBackBuffer();
    void OnPaint();
    void DrawToolbar(HDC dc);
    void DrawStatusBar(HDC dc);
    void DrawCanvas(HDC dc);
    void DrawFrame(HDC dc, double scale, int offX, int offY);
    void UpdateTitle();

    void ShowTip(int id);   // アイコンだけの表示のとき、名前を出す
    void HideTip();
    void DrawTip(HDC dc);

    int  HitButton(POINT pt) const;
    void OnButton(int id);
    void ShowContextMenu(POINT clientPt);   // 右クリックでツールバーと同じ項目を出す

    // 画像座標 <-> クライアント座標。画像座標は負値も許す（枠外）。
    POINT ClientToImage(POINT pt) const;      // 描画可能範囲へ丸める
    POINT ClientToImageRaw(POINT pt) const;   // 丸めない
    POINT ImageToClient(POINT pt) const;
    RECT  SheetRect() const;                 // 描画可能範囲（画像座標）
    bool  InSheet(POINT clientPt) const;
    RECT  OutputRect() const;                // 出力画像の範囲（画像座標）
    RECT  ContentRect() const;               // 表示・スクロールの対象範囲（画像座標）
    RECT  ImageRectToClient(const RECT& r) const;

    void BeginText(POINT clientPt);
    void CommitText();
    void CancelText();

    bool BuildBitmap(Dib& out);
    void SyncClipboard();
    void DoCopy();
    void DoSave();
    void DoSaveAs();   // 名前をつけて保存
    bool WritePng(const std::wstring& path);
    void SetStatus(const std::wstring& s);
    void InvalidateImageRect(const RECT& imgRect);

    // やり直し（消しゴムで形が変わるため、操作前の状態を丸ごと控える）
    void PushHistory();
    void Undo();
    void Redo();
    int  NextBadgeNumber() const;

    // 消しゴム
    double EraserRadius() const;
    void   ApplyErase(POINT imgPt);
    void   InvalidateEraserCursor();

    // 拡大縮小
    void ZoomAt(POINT clientPt, double factor);
    void ResetView();

    HINSTANCE inst_ = nullptr;
    HWND      hwnd_ = nullptr;
    Config*   cfg_  = nullptr;

    Dib     img_;
    HDC     imgDC_  = nullptr;
    HGDIOBJ imgOld_ = nullptr;

    HDC     backDC_  = nullptr;
    HBITMAP backBmp_ = nullptr;
    HGDIOBJ backOld_ = nullptr;
    int     backW_ = 0, backH_ = 0;

    // 表示レイアウト
    // ツールバーは幅に応じて縮む（アイコンだけになることもある）
    double tbScale_  = 1.0;
    int    tbH_      = 62;
    bool   tbLabels_ = true;

    RECT   canvas_ = {};
    double scale_  = 1.0;
    int    pad_     = 120;      // 画像の外側に描ける範囲（画像座標）
    int    workMargin_ = 80;    // 画像の外に見せておく作業用の余白（描くと広がる）
    int    dispX_ = 0, dispY_ = 0;   // 画像座標 (0,0) のクライアント座標
    int    dispW_ = 0, dispH_ = 0;   // 画像の表示サイズ

    // 表示倍率は一度決めたら保持する。ウィンドウを変えても勝手に拡縮しない。
    bool   scaleReady_ = false;
    bool   inLayout_   = false;

    // スクロール（内容が収まらないときだけバーが出る）
    int    scrollX_ = 0, scrollY_ = 0;
    int    contentW_ = 0, contentH_ = 0;   // 余白込みの表示上の大きさ

    bool   panning_    = false;      // 中ボタンドラッグで移動中
    POINT  panStart_   = {};
    int    panBaseX_ = 0, panBaseY_ = 0;

    bool   rzooming_   = false;      // 右ボタンドラッグで拡大縮小中
    bool   rzoomMoved_ = false;      // 実際に動いたか（動かなければメニューを出す）
    POINT  rzoomStart_ = {};         // 押した位置（ここを固定して拡縮する）
    double rzoomBase_  = 1.0;        // 押した時点の倍率

    Tool               tool_ = Tool::None;
    std::vector<Annot> annots_;
    std::vector<std::vector<Annot>> history_;
    std::vector<std::vector<Annot>> redo_;
    Annot              cur_;

    bool   erasing_    = false;
    bool   eraserOn_   = false;      // 消しゴムの円を表示中か
    POINT  eraserPt_   = {};

    // 長押しによる直線補正
    bool   strokeStraight_ = false;  // 直線に切り替わったか
    POINT  strokeStart_    = {};     // ストロークの始点（画像座標）
    POINT  strokeLast_     = {};     // 直近の位置（画像座標）
    void   StraightenStroke();
    bool               drawing_ = false;

    std::vector<EBtn> btns_;
    int   hover_ = 0;
    int   tipBtn_  = 0;      // 名前を出しているボタン（0 なら出していない）
    RECT  tipRect_ = {};

    // 線の太さスライダー
    RECT  sliderCell_  = {};
    bool  sliderDrag_  = false;
    void  SetPenWidthFromX(int clientX);

    HWND  edit_ = nullptr;
    POINT editClientPt_ = {};

    HICON   iconSmall_ = nullptr;
    HICON   iconBig_   = nullptr;
    bool    tracking_  = false;      // WM_MOUSELEAVE の購読中か
    bool    eraseChanged_ = false;   // 今回の消しゴム操作で実際に消えたか

    HFONT   uiFont_    = nullptr;
    HFONT   labelFont_ = nullptr;
    HFONT   editFont_  = nullptr;
    HCURSOR curArrow_  = nullptr;
    HCURSOR curHand_   = nullptr;    // 手のひらツール中のカーソル

    bool         frame_ = false;   // 画像のまわりに枠を付けるか
    std::wstring status_;
    std::wstring savedPath_;
    bool         dirty_ = false;
};
