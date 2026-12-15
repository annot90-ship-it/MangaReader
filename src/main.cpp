#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <sapi.h>
#include <sphelper.h>
#include <wrl.h>
#include <WebView2.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Globalization.h>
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
#include <deque>
#include <sstream>
#include <cwctype>
#include <regex>
#include <memory>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using namespace Gdiplus;
using namespace winrt;
using namespace winrt::Windows::Graphics::Imaging;
using namespace winrt::Windows::Media::Ocr;
using namespace winrt::Windows::Storage::Streams;
using namespace winrt::Windows::Globalization;
namespace fs = std::filesystem;

namespace {
constexpr int ID_URL=101, ID_GO=102, ID_IMAGES=103, ID_LIBRARY=104, ID_READ=105, ID_PAUSE=106, ID_PREV=107, ID_NEXT=108, ID_TITLE=109, ID_NAV_LIBRARY=110, ID_NAV_WEB=111, ID_NAV_LOCAL=112;
constexpr int SIDEBAR_W=224, TOP_H=118, FOOTER_H=62;
bool g_isFullscreen=false; WINDOWPLACEMENT g_placement{sizeof(WINDOWPLACEMENT)}; DWORD g_savedStyle=0;
HWND g_hwnd{}, g_url{}, g_title{}, g_status{};
ComPtr<ICoreWebView2Controller> g_controller;
ComPtr<ICoreWebView2> g_webview;
ULONG_PTR g_gdiplus{};
std::vector<fs::path> g_pages;
std::size_t g_page=0;
fs::path g_libraryRoot;
bool g_isPaused=false, g_showBrowser=true, g_capturePending=false;
HBRUSH g_darkBrush{}, g_panelBrush{}, g_sidebarBrush{}, g_accentBrush{};
HFONT g_uiFont{};
std::wstring g_lastText;
std::deque<std::wstring> g_spokenHistory;
ComPtr<IStream> g_currentFrame;
std::wstring NormalizePhrase(const std::wstring& value) {
    std::wstring out; bool pendingSpace=false;
    for(wchar_t c:value) {
        if(iswspace(c)) { pendingSpace=!out.empty(); continue; }
        if(pendingSpace) { out.push_back(L' '); pendingSpace=false; }
        out.push_back(static_cast<wchar_t>(towlower(c)));
    }
    return out;
}
bool AlreadySpoken(const std::wstring& phrase) {
    const auto key=NormalizePhrase(phrase);
    if(key.empty()) return true;
    if(std::find(g_spokenHistory.begin(),g_spokenHistory.end(),key)!=g_spokenHistory.end()) return true;
    g_spokenHistory.push_back(key);
    if(g_spokenHistory.size()>15) g_spokenHistory.pop_front();
    return false;
}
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
    if(g_isPaused || s.empty() || AlreadySpoken(s)) return;
    g_lastText=s;
    if(g_voice) {
        HRESULT hr=g_voice->Speak(s.c_str(),SPF_ASYNC|SPF_IS_NOT_XML,nullptr);
        if(FAILED(hr)) Status(L"Системная озвучка Windows недоступна. Проверьте установленные голоса.");
    } else Status(L"Не удалось запустить системную озвучку Windows.");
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
           EventRegistrationToken titleToken{};
           g_webview->add_DocumentTitleChanged(
             Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
               [](ICoreWebView2* view,IUnknown*)->HRESULT {
                 LPWSTR title=nullptr;
                 if(SUCCEEDED(view->get_DocumentTitle(&title))&&title) {
                   std::wstring value(title);
                   CoTaskMemFree(title);
                   if(!value.empty()&&g_title) SetWindowTextW(g_title,value.c_str());
                 }
                 return S_OK;
               }).Get(),&titleToken);
           RECT rc{}; GetClientRect(g_hwnd,&rc); rc.left=SIDEBAR_W+12; rc.top=TOP_H; rc.right-=12; rc.bottom-=FOOTER_H;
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
        if(!g_webview || !g_controller) return;
        g_capturePending=true;
        // MangaLib: подготавливаем страницы через API. OCR получает весь кадр WebView.
        const wchar_t* script = LR"JS((async()=>{
          if(location.hostname.endsWith('mangalib.me')){
            try{
              const apiEntry=performance.getEntriesByType('resource').map(x=>x.name).reverse().find(u=>/api\\.cdnlibs\\.org\\/api\\/manga\\/.+\\/chapter\\?/.test(u));
              if(apiEntry){
                const response=await fetch(apiEntry,{credentials:'include',headers:{'Accept':'application/json','Referer':location.origin+'/' }});
                if(response.ok){
                  const payload=await response.json(),data=payload.data||payload;
                  if(Array.isArray(data.pages)&&data.pages.length){
                    let root=document.getElementById('mangareader-api-pages');
                    if(!root){root=document.createElement('section');root.id='mangareader-api-pages';root.style.cssText='position:relative;z-index:2147483000;width:100%;max-width:1100px;margin:0 auto;background:#10131b;padding:8px 0;';document.body.prepend(root);}
                    if(root.dataset.chapter!==location.href){
                      root.replaceChildren();root.dataset.chapter=location.href;
                      for(const p of data.pages){
                        if(!p.url)continue;
                        const img=document.createElement('img');img.alt='Страница '+(p.slug||'');img.loading='eager';img.decoding='async';
                        img.style.cssText='display:block;width:100%;height:auto;max-width:100%;margin:0 auto 8px;';
                        const path=String(p.url).replace(/^\\/+/, '');
                        img.src='https://img3.cdnlibs.org/'+path;
                        img.onerror=()=>{if(!img.dataset.retry){img.dataset.retry='1';img.src='https://img3.cdnrulib.link/'+path;}};
                        root.appendChild(img);
                      }
                    }
                  }
                }
              }
            }catch(e){}
          }
          return true;
        })())JS";
        HRESULT hr=g_webview->ExecuteScript(script,
          Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [](HRESULT scriptResult,LPCWSTR)->HRESULT {
              if(FAILED(scriptResult)) { g_capturePending=false; Status(L"Не удалось подготовить страницу для захвата."); return S_OK; }
              if(!g_currentFrame) {
                HRESULT createHr=CreateStreamOnHGlobal(nullptr,TRUE,&g_currentFrame);
                if(FAILED(createHr)) { g_capturePending=false; Status(L"Не удалось подготовить снимок страницы."); return S_OK; }
              }
              LARGE_INTEGER frameStart{}; ULARGE_INTEGER frameSize{}; frameSize.QuadPart=0;
              if(FAILED(g_currentFrame->SetSize(frameSize))||FAILED(g_currentFrame->Seek(frameStart,STREAM_SEEK_SET,nullptr))) {
                g_capturePending=false; Status(L"Не удалось очистить буфер снимка страницы."); return S_OK;
              }
              HRESULT captureHr=g_webview->CapturePreview(
                COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG,g_currentFrame.Get(),
                Callback<ICoreWebView2CapturePreviewCompletedHandler>(
                  [](HRESULT result)->HRESULT {
                    try {
                      if(FAILED(result)) { g_capturePending=false; Status(L"Не удалось получить изображение страницы."); return S_OK; }
                      LARGE_INTEGER zero{};
                      if(FAILED(g_currentFrame->Seek(zero,STREAM_SEEK_SET,nullptr))) { g_capturePending=false; Status(L"Не удалось прочитать буфер снимка страницы."); return S_OK; }
                      Bitmap page(g_currentFrame.Get());
                      if(page.GetLastStatus()!=Ok) { g_capturePending=false; Status(L"Не удалось прочитать снимок страницы."); return S_OK; }
                      const std::wstring combined=RecognizeTwoPass(page);
                      if(!combined.empty()) {
                        std::wistringstream lines(combined); std::wstring phrase; bool spoken=false;
                        while(std::getline(lines,phrase)) {
                          if(!phrase.empty()) {
                            const auto key=NormalizePhrase(phrase);
                            const bool isNew=!key.empty()&&std::find(g_spokenHistory.begin(),g_spokenHistory.end(),key)==g_spokenHistory.end();
                            Speak(phrase);
                            if(isNew) spoken=true;
                          }
                        }
                        Status(spoken?L"Озвучены новые реплики.":L"Новых реплик нет: повторы пропущены.");
                      } else Status(L"Текст на видимой области страницы не обнаружен.");
                      g_capturePending=false;
                      return S_OK;
                    } catch(...) { g_capturePending=false; Status(L"Ошибка распознавания текста на снимке."); return S_OK; }
                  }).Get());
              if(FAILED(captureHr)) { g_capturePending=false; Status(L"Ошибка захвата изображения комикса."); }
              return S_OK;
            }).Get());
        if(FAILED(hr)) { g_capturePending=false; Status(L"Не удалось запустить захват страницы."); }
              } catch(...) {}
              if(regions.empty()) { g_capturePending=false; Status(L"На видимой области сайта не найдены изображения, canvas или SVG."); return S_OK; }
              if(!g_currentFrame) { HRESULT createHr=CreateStreamOnHGlobal(nullptr,TRUE,&g_currentFrame); if(FAILED(createHr)) { g_capturePending=false; Status(L"Не удалось подготовить снимок страницы."); return S_OK; } }
              LARGE_INTEGER frameStart{}; ULARGE_INTEGER frameSize{}; frameSize.QuadPart=0;
              if(FAILED(g_currentFrame->SetSize(frameSize))||FAILED(g_currentFrame->Seek(frameStart,STREAM_SEEK_SET,nullptr))) { g_capturePending=false; Status(L"Не удалось очистить буфер снимка страницы."); return S_OK; }
              HRESULT captureHr=g_webview->CapturePreview(
                COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG,g_currentFrame.Get(),
                Callback<ICoreWebView2CapturePreviewCompletedHandler>(
                  [regions,viewportW,viewportH](HRESULT result)->HRESULT {
                    try {
                    if(FAILED(result)) { g_capturePending=false; Status(L"Не удалось получить изображение страницы."); return S_OK; }
                    LARGE_INTEGER zero{}; if(FAILED(g_currentFrame->Seek(zero,STREAM_SEEK_SET,nullptr))) { g_capturePending=false; Status(L"Не удалось прочитать буфер снимка страницы."); return S_OK; }
                    Bitmap page(g_currentFrame.Get());
                    if(page.GetLastStatus()!=Ok) { g_capturePending=false; Status(L"Не удалось прочитать снимок страницы."); return S_OK; }
                    std::wstring combined;
                    const double scaleX=viewportW>0?static_cast<double>(page.GetWidth())/viewportW:1.0;
                    const double scaleY=viewportH>0?static_cast<double>(page.GetHeight())/viewportH:1.0;
                    for(const auto& r:regions) {
                      int x=(std::max)(0,static_cast<int>(r.X*scaleX)), y=(std::max)(0,static_cast<int>(r.Y*scaleY));
                      int right=(std::min)(static_cast<int>(page.GetWidth()),static_cast<int>((r.X+r.Width)*scaleX));
                      int bottom=(std::min)(static_cast<int>(page.GetHeight()),static_cast<int>((r.Y+r.Height)*scaleY));
                      if(right<=x||bottom<=y) continue;
                      Rect clipped(x,y,right-x,bottom-y);
                      std::unique_ptr<Bitmap> crop(page.Clone(clipped,PixelFormat32bppARGB));
                      if(!crop||crop->GetLastStatus()!=Ok) continue;
                      std::wstring part=RecognizeTwoPass(*crop);
                      if(part.empty()) continue;
                      if(combined.find(part)==std::wstring::npos) {
                        if(!combined.empty()) combined+=L"\n";
                        combined+=part;
                      }
                    }
                    if(!combined.empty()) {
                      std::wistringstream lines(combined); std::wstring phrase; bool spoken=false;
                      while(std::getline(lines,phrase)) {
                        if(!phrase.empty()) {
                          const auto key=NormalizePhrase(phrase);
                          const bool isNew=!key.empty()&&std::find(g_spokenHistory.begin(),g_spokenHistory.end(),key)==g_spokenHistory.end();
                          Speak(phrase);
                          if(isNew) spoken=true;
                        }
                      }
                      Status(spoken?L"Озвучены новые реплики.":L"Новых реплик нет: повторы пропущены.");
                    } else Status(L"В найденных изображениях текст не обнаружен.");
                    g_capturePending=false;
                    return S_OK;
                    } catch(...) { g_capturePending=false; Status(L"Ошибка распознавания текста на снимке."); return S_OK; }
                  }).Get());
              if(FAILED(captureHr)) { g_capturePending=false; Status(L"Ошибка захвата изображения комикса."); }
              return S_OK;
            }).Get());
        if(FAILED(hr)) { g_capturePending=false; Status(L"Не удалось определить область изображений."); }
    } catch(...) {
        g_capturePending=false;
        Status(L"Ошибка OCR. Проверьте наличие русского языкового пакета Windows.");
    }
}
void Layout() {
    RECT r{}; GetClientRect(g_hwnd,&r);
    const int contentW=(std::max)(420L,r.right-SIDEBAR_W-40);
    const int left=SIDEBAR_W+24;
    const int rightPad=18;
    const int fixed=86+10+170+10+112+10+100;
    const int urlW=(std::max)(170,contentW-fixed);
    MoveWindow(g_url,left,24,urlW,38,TRUE);
    int x=left+urlW+10;
    MoveWindow(GetDlgItem(g_hwnd,ID_GO),x,24,86,38,TRUE); x+=96;
    MoveWindow(g_title,x,24,170,38,TRUE); x+=180;
    MoveWindow(GetDlgItem(g_hwnd,ID_IMAGES),x,24,112,38,TRUE); x+=122;
    MoveWindow(GetDlgItem(g_hwnd,ID_LIBRARY),x,24,100,38,TRUE);
    MoveWindow(GetDlgItem(g_hwnd,ID_READ),SIDEBAR_W+24,72,108,34,TRUE);
    MoveWindow(GetDlgItem(g_hwnd,ID_PAUSE),SIDEBAR_W+140,72,108,34,TRUE);
    MoveWindow(GetDlgItem(g_hwnd,ID_PREV),SIDEBAR_W+258,72,68,34,TRUE);
    MoveWindow(GetDlgItem(g_hwnd,ID_NEXT),SIDEBAR_W+334,72,68,34,TRUE);
    MoveWindow(g_status,SIDEBAR_W+420,77,(std::max)(100,contentW-430),26,TRUE);
    if(g_controller) { RECT b{SIDEBAR_W+12,TOP_H,r.right-12,r.bottom-FOOTER_H}; g_controller->put_Bounds(b); }
}
LRESULT CALLBACK WndProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    switch(m) {
    case WM_CREATE:
        g_hwnd=h;
        g_url=CreateWindowW(L"EDIT",L"https://",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,0,0,0,0,h,(HMENU)ID_URL,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Открыть",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,0,0,0,0,h,(HMENU)ID_GO,nullptr,nullptr);
        g_title=CreateWindowW(L"EDIT",L"Название манхвы",WS_CHILD|WS_VISIBLE|WS_BORDER|ES_AUTOHSCROLL,0,0,0,0,h,(HMENU)ID_TITLE,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Добавить страницы",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,0,0,0,0,h,(HMENU)ID_IMAGES,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Библиотека",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,0,0,0,0,h,(HMENU)ID_LIBRARY,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Читать",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,0,0,0,0,h,(HMENU)ID_READ,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Пауза",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,0,0,0,0,h,(HMENU)ID_PAUSE,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Назад",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,0,0,0,0,h,(HMENU)ID_PREV,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Далее",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,0,0,0,0,h,(HMENU)ID_NEXT,nullptr,nullptr);
        g_status=CreateWindowW(L"STATIC",L"Готово к чтению",WS_CHILD|WS_VISIBLE,0,0,0,0,h,nullptr,nullptr,nullptr);
        g_darkBrush=CreateSolidBrush(RGB(16,19,27)); g_panelBrush=CreateSolidBrush(RGB(31,38,51));
        g_sidebarBrush=CreateSolidBrush(RGB(22,27,37)); g_accentBrush=CreateSolidBrush(RGB(111,86,214));
        CreateWindowW(L"STATIC",L"MANGAREADER",WS_CHILD|WS_VISIBLE,22,22,180,34,h,nullptr,nullptr,nullptr);
        CreateWindowW(L"STATIC",L"ЧИТАЛЬНАЯ СТУДИЯ",WS_CHILD|WS_VISIBLE,22,54,180,22,h,nullptr,nullptr,nullptr);
        CreateWindowW(L"STATIC",L"РАЗДЕЛЫ",WS_CHILD|WS_VISIBLE,22,112,180,22,h,nullptr,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Библиотека манхвы",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,14,142,196,34,h,(HMENU)ID_NAV_LIBRARY,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Онлайн-читалка",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,14,182,196,34,h,(HMENU)ID_NAV_WEB,nullptr,nullptr);
        CreateWindowW(L"BUTTON",L"Локальные страницы",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,14,222,196,34,h,(HMENU)ID_NAV_LOCAL,nullptr,nullptr);
        CreateWindowW(L"STATIC",L"ОЗВУЧИВАНИЕ",WS_CHILD|WS_VISIBLE,22,286,180,22,h,nullptr,nullptr,nullptr);
        CreateWindowW(L"STATIC",L"Голос Windows · Русский",WS_CHILD|WS_VISIBLE,22,320,190,30,h,nullptr,nullptr,nullptr);
        CreateWindowW(L"STATIC",L"Поддержка до Full HD",WS_CHILD|WS_VISIBLE,22,356,190,30,h,nullptr,nullptr,nullptr);
        ApplyUiFont(h);
        InitBrowser(); SetTimer(h,1,2500,nullptr); return 0;
    case WM_SIZE: Layout(); return 0;
    case WM_GETMINMAXINFO: { auto* mm=(MINMAXINFO*)l; mm->ptMinTrackSize.x=1100; mm->ptMinTrackSize.y=700; return 0; }
    case WM_KEYDOWN: if(w==VK_F11){ if(!g_isFullscreen){g_savedStyle=(DWORD)GetWindowLongPtrW(h,GWL_STYLE);GetWindowPlacement(h,&g_placement);SetWindowLongPtrW(h,GWL_STYLE,g_savedStyle&~WS_OVERLAPPEDWINDOW);MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),&mi);SetWindowPos(h,HWND_TOP,mi.rcMonitor.left,mi.rcMonitor.top,mi.rcMonitor.right-mi.rcMonitor.left,mi.rcMonitor.bottom-mi.rcMonitor.top,SWP_FRAMECHANGED);g_isFullscreen=true;}else{SetWindowLongPtrW(h,GWL_STYLE,g_savedStyle);SetWindowPlacement(h,&g_placement);SetWindowPos(h,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);g_isFullscreen=false;} return 0;} break;
    case WM_ERASEBKGND: { HDC dc=(HDC)w; RECT r{}; GetClientRect(h,&r); FillRect(dc,&r,g_darkBrush); RECT side{0,0,SIDEBAR_W,r.bottom}; FillRect(dc,&side,g_sidebarBrush); RECT top{SIDEBAR_W,0,r.right,TOP_H}; FillRect(dc,&top,g_panelBrush); RECT bottom{SIDEBAR_W,r.bottom-FOOTER_H,r.right,r.bottom}; FillRect(dc,&bottom,g_panelBrush); return 1; }
    case WM_CTLCOLORSTATIC: { HDC dc=(HDC)w; HWND child=(HWND)l; RECT cr{}; GetWindowRect(child,&cr); MapWindowPoints(nullptr,h,(POINT*)&cr,2); if(cr.right<=SIDEBAR_W){SetTextColor(dc,RGB(191,199,216));SetBkColor(dc,RGB(22,27,37));return (LRESULT)g_sidebarBrush;} SetTextColor(dc,RGB(224,229,238)); SetBkColor(dc,RGB(16,19,27)); return (LRESULT)g_darkBrush; }
    case WM_CTLCOLOREDIT: { HDC dc=(HDC)w; SetTextColor(dc,RGB(242,244,248)); SetBkColor(dc,RGB(31,36,46)); return (LRESULT)g_panelBrush; }
    case WM_CTLCOLORBTN: { HDC dc=(HDC)w; SetTextColor(dc,RGB(242,244,248)); SetBkColor(dc,RGB(45,53,67)); return (LRESULT)g_panelBrush; }
    case WM_DRAWITEM: {
        auto* item=reinterpret_cast<DRAWITEMSTRUCT*>(l);
        if(item&&item->CtlType==ODT_BUTTON) {
            HDC dc=item->hDC; RECT rc=item->rcItem;
            bool primary=item->CtlID==ID_READ;
            bool pressed=(item->itemState&ODS_SELECTED)!=0;
            COLORREF fill=primary?RGB(111,86,214):(pressed?RGB(58,67,85):RGB(43,51,66));
            HBRUSH brush=CreateSolidBrush(fill); HBRUSH old=(HBRUSH)SelectObject(dc,brush);
            HPEN pen=CreatePen(PS_SOLID,1,fill); HPEN oldPen=(HPEN)SelectObject(dc,pen);
            RoundRect(dc,rc.left,rc.top,rc.right,rc.bottom,10,10);
            SetBkMode(dc,TRANSPARENT); SetTextColor(dc,RGB(248,249,252));
            wchar_t caption[128]{}; GetWindowTextW(item->hwndItem,caption,128);
            HFONT oldFont=(HFONT)SelectObject(dc,g_uiFont);
            DrawTextW(dc,caption,-1,&rc,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            SelectObject(dc,oldFont); SelectObject(dc,old); SelectObject(dc,oldPen); DeleteObject(brush); DeleteObject(pen);
            return TRUE;
        }
        break;
    }
    case WM_COMMAND:
        switch(LOWORD(w)) {
        case ID_GO: Navigate(); break;
        case ID_IMAGES: LoadImages(); break;
        case ID_LIBRARY:
        case ID_NAV_LIBRARY: fs::create_directories(AppRoot()/L"Библиотека"); ShellExecuteW(h,L"open",(AppRoot()/L"Библиотека").c_str(),nullptr,nullptr,SW_SHOW); Status(L"Открыта библиотека сохранённых страниц."); break;
        case ID_NAV_WEB: g_showBrowser=true; if(g_controller) g_controller->put_IsVisible(TRUE); Status(L"Откройте сайт манхвы в онлайн-читалке."); break;
        case ID_NAV_LOCAL: if(!g_pages.empty()){g_showBrowser=false;if(g_controller)g_controller->put_IsVisible(FALSE);InvalidateRect(h,nullptr,TRUE);Status(L"Открыты локальные страницы манхвы.");}else{LoadImages();} break;
        case ID_READ: ReadCurrent(); break;
        case ID_PAUSE:
            g_isPaused=!g_isPaused;
            if(g_isPaused) {
                if(g_voice) g_voice->Speak(L"",SPF_PURGEBEFORESPEAK,nullptr);
                SetWindowTextW(GetDlgItem(h,ID_PAUSE),L"Продолжить");
                Status(L"Чтение приостановлено.");
            } else {
                SetWindowTextW(GetDlgItem(h,ID_PAUSE),L"Пауза");
                Status(L"Чтение продолжается.");
                ReadCurrent();
            }
            break;
        case ID_PREV:
            if(!g_showBrowser&&g_page>0){--g_page;InvalidateRect(h,nullptr,TRUE);SaveProgress();ReadCurrent();}
            else if(g_showBrowser&&g_webview){g_webview->ExecuteScript(L"window.scrollBy({top:-Math.max(400,innerHeight*0.8),behavior:'smooth'});",nullptr);g_lastText.clear();ReadCurrent();}
            break;
        case ID_NEXT:
            if(!g_showBrowser&&g_page+1<g_pages.size()){++g_page;InvalidateRect(h,nullptr,TRUE);SaveProgress();ReadCurrent();}
            else if(g_showBrowser&&g_webview&&!g_capturePending){g_capturePending=true;g_webview->ExecuteScript(L"window.scrollBy(0,innerHeight*0.8);",Callback<ICoreWebView2ExecuteScriptCompletedHandler>([](HRESULT result,LPCWSTR)->HRESULT{if(FAILED(result)){g_capturePending=false;Status(L"Не удалось прокрутить страницу.");return S_OK;}g_capturePending=false;ReadCurrent();return S_OK;}).Get());}
            break;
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
    case WM_DESTROY: KillTimer(h,1); if(g_controller) g_controller->Close(); if(g_uiFont) DeleteObject(g_uiFont); if(g_darkBrush) DeleteObject(g_darkBrush); if(g_panelBrush) DeleteObject(g_panelBrush); if(g_sidebarBrush) DeleteObject(g_sidebarBrush); if(g_accentBrush) DeleteObject(g_accentBrush); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GdiplusStartupInput gd; GdiplusStartup(&g_gdiplus,&gd,nullptr);
    winrt::init_apartment(apartment_type::single_threaded);
    CoCreateInstance(CLSID_SpVoice,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&g_voice));
    if(g_voice) {
        ISpObjectToken* russianVoice=nullptr;
        if(SUCCEEDED(SpFindBestToken(SPCAT_VOICES,L"Language=419",nullptr,&russianVoice))&&russianVoice) {
            g_voice->SetVoice(russianVoice);
            russianVoice->Release();
        }
    }
    Language russianLanguage(L"ru-RU");
    if(OcrEngine::IsLanguageSupported(russianLanguage))
        g_ocr=OcrEngine::TryCreateFromLanguage(russianLanguage);
    else
        g_ocr=nullptr;
    WNDCLASSW wc{}; wc.lpfnWndProc=WndProc; wc.hInstance=instance;
    wc.lpszClassName=L"MangaReaderWindow"; wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
    wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1); RegisterClassW(&wc);
    int screenW=GetSystemMetrics(SM_CXSCREEN), screenH=GetSystemMetrics(SM_CYSCREEN);
    int windowW=(std::min)(1600,(std::max)(1100,screenW-48));
    int windowH=(std::min)(900,(std::max)(700,screenH-96));
    HWND window=CreateWindowW(wc.lpszClassName,L"MangaReader — библиотека манхвы",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        CW_USEDEFAULT,CW_USEDEFAULT,windowW,windowH,nullptr,nullptr,instance,nullptr);
    if(!window) return 1;
    ShowWindow(window,show); UpdateWindow(window);
    MSG msg{}; while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    GdiplusShutdown(g_gdiplus); winrt::uninit_apartment(); return 0;
}
