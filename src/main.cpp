#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <sapi.h>
#include <wrl.h>
#include <WebView2.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>
#include <gdiplus.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using namespace Gdiplus;
using namespace winrt;
using namespace winrt::Windows::Graphics::Imaging;
using namespace winrt::Windows::Media::Ocr;
using namespace winrt::Windows::Storage::Streams;
namespace fs = std::filesystem;

namespace {
constexpr int ID_URL=101, ID_GO=102, ID_IMAGES=103, ID_LIBRARY=104, ID_READ=105, ID_PAUSE=106, ID_PREV=107, ID_NEXT=108, ID_TITLE=109;
HWND g_hwnd{}, g_url{}, g_title{}, g_status{};
ComPtr<ICoreWebView2Controller> g_controller;
ComPtr<ICoreWebView2> g_webview;
ULONG_PTR g_gdiplus{};
std::vector<fs::path> g_pages;
std::size_t g_page=0;
fs::path g_libraryRoot;
bool g_isPaused=false, g_showBrowser=true, g_capturePending=false;
HBRUSH g_darkBrush{}, g_panelBrush{};
HFONT g_uiFont{};
std::wstring g_lastText;
ComPtr<ISpVoice> g_voice;
OcrEngine g_ocr{nullptr};

fs::path AppRoot() {
    wchar_t p[MAX_PATH]{};
    GetEnvironmentVariableW(L"LOCALAPPDATA",p,MAX_PATH);
    return fs::path(p)/L"MangaReader";
}
std::wstring SafeName(std::wstring s) {
    for (auto& c:s)
        if (c==L'<'||c==L'>'||c==L':'||c==L'"'||c==L'/'||c==L'\\'||c==L'|'||c==L'?'||c==L'*') c=L'_';
    while(!s.empty() && (s.back()==L'.'||s.back()==L' ')) s.pop_back();
    return s.empty()?L"Без названия":s;
}
void Status(const std::wstring& s) { if(g_status) SetWindowTextW(g_status,s.c_str()); }
void ApplyUiFont(HWND parent) {
    g_uiFont=CreateFontW(-16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Segoe UI");
    for(HWND child=GetWindow(parent,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)) SendMessageW(child,WM_SETFONT,(WPARAM)g_uiFont,TRUE);
}
void Speak(const std::wstring& s) {
    if(g_isPaused || s.empty() || s==g_lastText) return;
    g_lastText=s;
    if(g_voice) g_voice->Speak(s.c_str(),SPF_ASYNC|SPF_IS_NOT_XML,nullptr);
}
std::wstring OcrBitmap(Bitmap& bmp) {
    if(!g_ocr) return L"";
    UINT w=bmp.GetWidth(), h=bmp.GetHeight();
    if(!w||!h||w>8000||h>12000) return L"";
    BitmapData data{}; Rect rect(0,0,w,h);
    if(bmp.LockBits(&rect,ImageLockModeRead,PixelFormat32bppARGB,&data)!=Ok) return L"";
    std::vector<uint8_t> px(static_cast<size_t>(w)*h*4);
    for(UINT y=0;y<h;y++) {
        auto* src=reinterpret_cast<uint8_t*>(data.Scan0)+static_cast<ptrdiff_t>(y)*data.Stride;
        std::memcpy(px.data()+static_cast<size_t>(y)*w*4,src,static_cast<size_t>(w)*4);
    }
    bmp.UnlockBits(&data);
    DataWriter writer; writer.WriteBytes(array_view<uint8_t const>(px));
    auto sb=SoftwareBitmap::CreateCopyFromBuffer(writer.DetachBuffer(),BitmapPixelFormat::Bgra8,w,h,BitmapAlphaMode::Ignore);
    auto result=g_ocr.RecognizeAsync(sb).get();
    std::wstring out;
    for(auto const& line:result.Lines()) {
        std::wstring t=line.Text().c_str();
        size_t letters=0; for(wchar_t c:t) if(iswalpha(c)) ++letters;
        if(letters<2) continue;
        if(!out.empty()) out+=L"\n";
        out+=t;
    }
    return out;
}
std::wstring RecognizeTwoPass(Bitmap& source) {
    // Проход 1: обычное изображение — реплики в облачках.
    std::wstring first=OcrBitmap(source);
    // Проход 2: контрастное изображение — надписи поверх рисунка.
    Bitmap enhanced(source.GetWidth(),source.GetHeight(),PixelFormat32bppARGB);
    Graphics graphics(&enhanced);
    graphics.DrawImage(&source,0,0,source.GetWidth(),source.GetHeight());
    UINT w=enhanced.GetWidth(), h=enhanced.GetHeight();
    BitmapData data{}; Rect rect(0,0,w,h);
    if(enhanced.LockBits(&rect,(ImageLockModeRead | ImageLockModeWrite),PixelFormat32bppARGB,&data)==Ok) {
        for(UINT y=0;y<h;y++) {
            auto* row=reinterpret_cast<uint8_t*>(data.Scan0)+static_cast<ptrdiff_t>(y)*data.Stride;
            for(UINT x=0;x<w;x++) {
                auto* q=row+x*4;
                int gray=(q[0]*11+q[1]*59+q[2]*30)/100;
                uint8_t v=gray<178?0:255;
                q[0]=q[1]=q[2]=v;
            }
        }
        enhanced.UnlockBits(&data);
    }
    std::wstring second=OcrBitmap(enhanced);
    if(first.empty()) return second;
    if(second.empty()||second==first) return first;
    return first+L"\n"+second;
}
void SaveProgress() {
    if(g_pages.empty()||g_libraryRoot.empty()) return;
    fs::create_directories(g_libraryRoot);
    std::wofstream f(g_libraryRoot/L"progress.txt");
    f<<(g_page+1)<<L"\n";
}
void LoadImages() {
    wchar_t files[32768]{};
    OPENFILENAMEW ofn{}; ofn.lStructSize=sizeof(ofn); ofn.hwndOwner=g_hwnd;
    ofn.lpstrFile=files; ofn.nMaxFile=32768;
    ofn.lpstrFilter=L"Изображения манхвы\0*.jpg;*.jpeg;*.png;*.bmp;*.webp\0Все файлы\0*.*\0";
    ofn.Flags=OFN_EXPLORER|OFN_ALLOWMULTISELECT|OFN_FILEMUSTEXIST;
    if(!GetOpenFileNameW(&ofn)) return;
    std::vector<fs::path> selected;
    wchar_t* p=files; fs::path directory=p; p+=wcslen(p)+1;
    if(*p==0) selected.push_back(directory);
    else while(*p) { selected.push_back(directory/p); p+=wcslen(p)+1; }
    int n=GetWindowTextLengthW(g_title);
    std::vector<wchar_t> title(static_cast<size_t>(n)+1);
    GetWindowTextW(g_title,title.data(),n+1);
    std::wstring name=SafeName(title.data());
    g_libraryRoot=AppRoot()/L"Библиотека"/name;
    fs::path pagesFolder=g_libraryRoot/L"Страницы";
    fs::create_directories(pagesFolder);
    g_pages.clear();
    for(auto& src:selected) {
        fs::path dst=pagesFolder/(std::to_wstring(g_pages.size()+1)+src.extension().wstring());
        std::error_code ec;
        fs::copy_file(src,dst,fs::copy_options::overwrite_existing,ec);
        if(!ec) g_pages.push_back(dst);
    }
    g_page=0; g_showBrowser=false;
    if(g_controller) g_controller->put_IsVisible(FALSE);
    InvalidateRect(g_hwnd,nullptr,TRUE);
    Status(L"Загружено и сохранено страниц: "+std::to_wstring(g_pages.size()));
}
void Navigate() {
    int n=GetWindowTextLengthW(g_url);
    std::vector<wchar_t> value(static_cast<size_t>(n)+1);
    GetWindowTextW(g_url,value.data(),n+1);
    std::wstring url=value.data();
    if(url.find(L"://")==std::wstring::npos) url=L"https://"+url;
    if(g_webview) {
        g_webview->Navigate(url.c_str()); g_showBrowser=true;
        if(g_controller) g_controller->put_IsVisible(TRUE);
    }
}
void InitBrowser() {
    CreateCoreWebView2EnvironmentWithOptions(nullptr,nullptr,nullptr,
      Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
       [](HRESULT hr,ICoreWebView2Environment* env)->HRESULT {
        if(FAILED(hr)||!env) { Status(L"Браузер недоступен. Установите Microsoft Edge WebView2 Runtime."); return hr; }
        return env->CreateCoreWebView2Controller(g_hwnd,
         Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
          [](HRESULT result,ICoreWebView2Controller* controller)->HRESULT {
           if(FAILED(result)||!controller) return result;
           g_controller=controller; g_controller->get_CoreWebView2(&g_webview);
           RECT rc{}; GetClientRect(g_hwnd,&rc); rc.top=82;
           g_controller->put_Bounds(rc); g_controller->put_IsVisible(TRUE);
           return S_OK;
          }).Get());
       }).Get());
}
void ReadCurrent() {
    if(g_isPaused || g_capturePending) return;
    try {
        if(!g_showBrowser) {
            if(g_pages.empty()) return;
            Bitmap bmp(g_pages[g_page].c_str());
            std::wstring text=RecognizeTwoPass(bmp);
            if(!text.empty()) { Speak(text); Status(L"Текст страницы распознан."); }
            else Status(L"Текст на странице не обнаружен.");
            SaveProgress();
            return;
        }
        // Захват только содержимого встроенного WebView2 — не рабочего стола.
        if(!g_webview || !g_controller) return;
        g_capturePending=true;
        ComPtr<IStream> stream;
        HRESULT hr=CreateStreamOnHGlobal(nullptr,TRUE,&stream);
        if(FAILED(hr)) { g_capturePending=false; Status(L"Не удалось подготовить снимок страницы."); return; }
        hr=g_webview->CapturePreview(
            COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG,
            stream.Get(),
            Callback<ICoreWebView2CapturePreviewCompletedHandler>(
                [stream](HRESULT captureResult)->HRESULT {
                    g_capturePending=false;
                    if(FAILED(captureResult)) { Status(L"Не удалось получить изображение страницы."); return captureResult; }
                    LARGE_INTEGER zero{}; stream->Seek(zero,STREAM_SEEK_SET,nullptr);
                    Bitmap bmp(stream.Get());
                    if(bmp.GetLastStatus()!=Ok) { Status(L"Не удалось прочитать изображение страницы."); return S_OK; }
                    std::wstring text=RecognizeTwoPass(bmp);
                    if(!text.empty()) { Speak(text); Status(L"Распознан текст только внутри встроенной страницы."); }
                    else Status(L"Текст комикса не обнаружен в видимой области.");
                    return S_OK;
                }).Get());
        if(FAILED(hr)) { g_capturePending=false; Status(L"Ошибка захвата встроенной страницы."); }
    } catch(...) {
        g_capturePending=false;
        Status(L"Ошибка OCR. Проверьте языковой пакет распознавания Windows.");
    }
}
void Layout() {
    RECT r{}; GetClientRect(g_hwnd,&r);
    MoveWindow(g_url,12,12,r.right-500,30,TRUE);
    MoveWindow(GetDlgItem(g_hwnd,ID_GO),r.right-480,12,70,30,TRUE);
    MoveWindow(g_title,r.right-400,12,220,30,TRUE);
    MoveWindow(GetDlgItem(g_hwnd,ID_IMAGES),r.right-172,12,78,30,TRUE);
    MoveWindow(GetDlgItem(g_hwnd,ID_LIBRARY),r.right-90,12,78,30,TRUE);
    MoveWindow(GetDlgItem(g_hwnd,ID_READ),12,48,100,28,TRUE);
    MoveWindow(GetDlgItem(g_hwnd,ID_PAUSE),118,48,100,28,TRUE);
    MoveWindow(GetDlgItem(g_hwnd,ID_PREV),224,48,55,28,TRUE);
    MoveWindow(GetDlgItem(g_hwnd,ID_NEXT),285,48,55,28,TRUE);
    MoveWindow(g_status,350,51,r.right-362,24,TRUE);
    if(g_controller) { RECT b{0,82,r.right,r.bottom}; g_controller->put_Bounds(b); }
}
LRESULT CALLBACK WndProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    switch(m) {
    case WM_CREATE:
        g_hwnd=h;
        g_url=CreateWindowW(L"EDIT",L"https://",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,0,0,0,0,h,(HMENU)ID_URL,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Открыть",WS_CHILD|WS_VISIBLE,0,0,0,0,h,(HMENU)ID_GO,nullptr,nullptr);
        g_title=CreateWindowW(L"EDIT",L"Название манхвы",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,0,0,0,0,h,(HMENU)ID_TITLE,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Добавить страницы",WS_CHILD|WS_VISIBLE,0,0,0,0,h,(HMENU)ID_IMAGES,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Библиотека",WS_CHILD|WS_VISIBLE,0,0,0,0,h,(HMENU)ID_LIBRARY,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Читать",WS_CHILD|WS_VISIBLE,0,0,0,0,h,(HMENU)ID_READ,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Пауза",WS_CHILD|WS_VISIBLE,0,0,0,0,h,(HMENU)ID_PAUSE,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Назад",WS_CHILD|WS_VISIBLE,0,0,0,0,h,(HMENU)ID_PREV,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Далее",WS_CHILD|WS_VISIBLE,0,0,0,0,h,(HMENU)ID_NEXT,nullptr,nullptr);
        g_status=CreateWindowW(L"STATIC",L"Готово к чтению",WS_CHILD|WS_VISIBLE,0,0,0,0,h,nullptr,nullptr,nullptr);
        g_darkBrush=CreateSolidBrush(RGB(19,22,29)); g_panelBrush=CreateSolidBrush(RGB(31,36,46));
        ApplyUiFont(h);
        InitBrowser(); SetTimer(h,1,2500,nullptr); return 0;
    case WM_SIZE: Layout(); return 0;
    case WM_ERASEBKGND: { RECT r{}; GetClientRect(h,&r); FillRect((HDC)w,&r,g_darkBrush); return 1; }
    case WM_CTLCOLORSTATIC: { HDC dc=(HDC)w; SetTextColor(dc,RGB(224,229,238)); SetBkColor(dc,RGB(19,22,29)); return (LRESULT)g_darkBrush; }
    case WM_CTLCOLOREDIT: { HDC dc=(HDC)w; SetTextColor(dc,RGB(242,244,248)); SetBkColor(dc,RGB(31,36,46)); return (LRESULT)g_panelBrush; }
    case WM_CTLCOLORBTN: { HDC dc=(HDC)w; SetTextColor(dc,RGB(242,244,248)); SetBkColor(dc,RGB(45,53,67)); return (LRESULT)g_panelBrush; }
    case WM_COMMAND:
        switch(LOWORD(w)) {
        case ID_GO: Navigate(); break;
        case ID_IMAGES: LoadImages(); break;
        case ID_LIBRARY: fs::create_directories(AppRoot()/L"Библиотека"); ShellExecuteW(h,L"open",(AppRoot()/L"Библиотека").c_str(),nullptr,nullptr,SW_SHOW); break;
        case ID_READ: ReadCurrent(); break;
        case ID_PAUSE:
            g_isPaused=!g_isPaused;
            if(g_voice) g_voice->Speak(L"",SPF_PURGEBEFORESPEAK,nullptr);
            SetWindowTextW(GetDlgItem(h,ID_PAUSE),g_isPaused?L"Продолжить":L"Пауза"); break;
        case ID_PREV: if(g_page>0){--g_page;InvalidateRect(h,nullptr,TRUE);SaveProgress();} break;
        case ID_NEXT: if(g_page+1<g_pages.size()){++g_page;InvalidateRect(h,nullptr,TRUE);SaveProgress();} break;
        } return 0;
    case WM_TIMER: if(g_showBrowser&&!g_isPaused&&!IsIconic(h)&&GetForegroundWindow()==h) ReadCurrent(); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc=BeginPaint(h,&ps); RECT r{}; GetClientRect(h,&r);
        if(!g_showBrowser&&!g_pages.empty()) {
            Graphics gr(dc); Bitmap bmp(g_pages[g_page].c_str());
            if(bmp.GetLastStatus()==Ok && bmp.GetWidth() && bmp.GetHeight()) {
                float sx=static_cast<float>(r.right)/bmp.GetWidth();
                float sy=static_cast<float>(r.bottom-82)/bmp.GetHeight();
                float scale=(std::min)(sx,sy);
                int dw=static_cast<int>(bmp.GetWidth()*scale), dh=static_cast<int>(bmp.GetHeight()*scale);
                gr.DrawImage(&bmp,(r.right-dw)/2,82+(r.bottom-82-dh)/2,dw,dh);
            }
        }
        EndPaint(h,&ps); return 0;
    }
    case WM_DESTROY: KillTimer(h,1); if(g_controller) g_controller->Close(); if(g_uiFont) DeleteObject(g_uiFont); if(g_darkBrush) DeleteObject(g_darkBrush); if(g_panelBrush) DeleteObject(g_panelBrush); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int show) {
    SetProcessDPIAware();
    GdiplusStartupInput gd; GdiplusStartup(&g_gdiplus,&gd,nullptr);
    winrt::init_apartment(apartment_type::single_threaded);
    CoCreateInstance(CLSID_SpVoice,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&g_voice));
    g_ocr=OcrEngine::TryCreateFromUserProfileLanguages();
    WNDCLASSW wc{}; wc.lpfnWndProc=WndProc; wc.hInstance=instance;
    wc.lpszClassName=L"MangaReaderWindow"; wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
    wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1); RegisterClassW(&wc);
    HWND window=CreateWindowW(wc.lpszClassName,L"MangaReader — библиотека манхвы",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        CW_USEDEFAULT,CW_USEDEFAULT,1280,820,nullptr,nullptr,instance,nullptr);
    if(!window) return 1;
    ShowWindow(window,show); UpdateWindow(window);
    MSG msg{}; while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    GdiplusShutdown(g_gdiplus); winrt::uninit_apartment(); return 0;
}
