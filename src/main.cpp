#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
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
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <mmsystem.h>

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
constexpr int ID_URL=101, ID_GO=102, ID_IMAGES=103, ID_LIBRARY=104, ID_READ=105, ID_PAUSE=106, ID_PREV=107, ID_NEXT=108, ID_TITLE=109, ID_NAV_LIBRARY=110, ID_NAV_WEB=111, ID_NAV_LOCAL=112, ID_VOICE=113;
constexpr int SIDEBAR_W=224, TOP_H=118, FOOTER_H=62;
bool g_isFullscreen=false; WINDOWPLACEMENT g_placement{sizeof(WINDOWPLACEMENT)}; DWORD g_savedStyle=0;
HWND g_hwnd{}, g_url{}, g_title{}, g_status{};
ComPtr<ICoreWebView2Controller> g_controller;
ComPtr<ICoreWebView2> g_webview;
ULONG_PTR g_gdiplus{};
std::vector<fs::path> g_pages;
std::size_t g_page=0;
fs::path g_libraryRoot;
std::atomic<bool> g_isPaused{false};
bool g_showBrowser=true, g_capturePending=false;
HBRUSH g_darkBrush{}, g_panelBrush{}, g_sidebarBrush{}, g_accentBrush{};
HFONT g_uiFont{};
std::wstring g_lastText;
std::deque<std::wstring> g_spokenHistory;
std::deque<std::wstring> g_audioQueue;
std::mutex g_audioMutex;
std::condition_variable g_audioReady;
std::thread g_audioWorker;
std::atomic<bool> g_audioStopping{false};
std::atomic<int> g_voiceMode{0};
HWND g_voiceSelector{};
HANDLE g_piperInput{}, g_piperOutput{};
PROCESS_INFORMATION g_piperProcess{};
ComPtr<IStream> g_currentFrame;
std::wstring NormalizePhrase(const std::wstring& value) {
    std::wstring out; bool pendingSpace=false;
    for(wchar_t c:value) {
        if(iswspace(c)) { pendingSpace=!out.empty(); continue; }
        if(pendingSpace) { out.push_back(L' '); pendingSpace=false; }
        out.push_back(c);
    }
    if(!out.empty()) CharLowerBuffW(out.data(),static_cast<DWORD>(out.size()));
    return out;
}
double Similarity(const std::wstring& a,const std::wstring& b) {
    if(a.empty()||b.empty()) return 0.0;
    const size_t longest=(std::max)(a.size(),b.size());
    std::vector<size_t> previous(b.size()+1),current(b.size()+1);
    for(size_t j=0;j<=b.size();++j) previous[j]=j;
    for(size_t i=1;i<=a.size();++i) {
        current[0]=i;
        for(size_t j=1;j<=b.size();++j)
            current[j]=(std::min)({current[j-1]+1,previous[j]+1,previous[j-1]+(a[i-1]==b[j-1]?0u:1u)});
        previous.swap(current);
    }
    return 1.0-static_cast<double>(previous[b.size()])/static_cast<double>(longest);
}
bool AlreadySpoken(const std::wstring& phrase) {
    const auto key=NormalizePhrase(phrase);
    if(key.empty()) return true;
    if(key.size()<12) {
        size_t checked=0;
        for(auto it=g_spokenHistory.rbegin();it!=g_spokenHistory.rend()&&checked<5;++it,++checked)
            if(key==*it) return true;
    } else if(key.size()<15) {
        for(const auto& spoken:g_spokenHistory) if(key==spoken) return true;
    } else {
        for(const auto& spoken:g_spokenHistory) if(Similarity(key,spoken)>0.80) return true;
    }
    g_spokenHistory.push_back(key);
    if(g_spokenHistory.size()>30) g_spokenHistory.pop_front();
    return false;
}
OcrEngine g_ocr{nullptr};
fs::path ExecutableRoot() {
    wchar_t path[32768]{};
    GetModuleFileNameW(nullptr,path,32768);
    return fs::path(path).parent_path();
}
fs::path TtsRoot() { return ExecutableRoot()/L"resources"/L"tts"; }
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
bool FemaleText(const std::wstring& text) {
    std::wistringstream in(NormalizePhrase(text)); std::wstring word;
    const std::vector<std::wstring> forms={L"сказала",L"подумала",L"сделала",L"ответила",L"спросила",L"улыбнулась",L"посмотрела",L"решила",L"прошептала",L"крикнула",L"была"};
    while(in>>word) for(const auto& form:forms) if(word==form) return true;
    return false;
}
bool MaleText(const std::wstring& text) {
    std::wistringstream in(NormalizePhrase(text)); std::wstring word;
    const std::vector<std::wstring> forms={L"сказал",L"подумал",L"сделал",L"ответил",L"спросил",L"улыбнулся",L"посмотрел",L"решил",L"прошептал",L"крикнул",L"был"};
    while(in>>word) for(const auto& form:forms) if(word==form) return true;
    return false;
}
fs::path VoiceModel(const std::wstring& text) {
    const bool female=g_voiceMode==1 || (g_voiceMode==0 && FemaleText(text) && !MaleText(text));
    return TtsRoot()/L"voices"/(female?L"ru_RU-irina-medium.onnx":L"ru_RU-ruslan-medium.onnx");
}
void StopPiperProcess();
bool StartPiperProcess() {
    if(g_piperProcess.hProcess) {
        if(WaitForSingleObject(g_piperProcess.hProcess,0)==WAIT_TIMEOUT) return true;
        StopPiperProcess();
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
    HANDLE outRead{},outWrite{},inRead{},inWrite{};
    if(!CreatePipe(&outRead,&outWrite,&sa,0)) return false;
    if(!SetHandleInformation(outRead,HANDLE_FLAG_INHERIT,0)||!CreatePipe(&inRead,&inWrite,&sa,0)) {
        CloseHandle(outRead); CloseHandle(outWrite); return false;
    }
    SetHandleInformation(inWrite,HANDLE_FLAG_INHERIT,0);
    HANDLE nullHandle=CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    STARTUPINFOW si{}; si.cb=sizeof(si); si.dwFlags=STARTF_USESTDHANDLES|STARTF_USESHOWWINDOW;
    si.wShowWindow=SW_HIDE; si.hStdInput=inRead; si.hStdOutput=outWrite; si.hStdError=nullHandle;
    const fs::path root=TtsRoot(), python=root/L"python"/L"python.exe", script=root/L"piper_worker.py";
    if(!fs::exists(python)||!fs::exists(script)) {
        CloseHandle(outRead); CloseHandle(outWrite); CloseHandle(inRead); CloseHandle(inWrite); CloseHandle(nullHandle);
        Status(L"Не найдены файлы офлайн Piper TTS."); return false;
    }
    std::wstring command=L"\""+python.wstring()+L"\" -X utf8 \""+script.wstring()+L"\"";
    PROCESS_INFORMATION pi{};
    BOOL ok=CreateProcessW(python.c_str(),command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,root.c_str(),&si,&pi);
    CloseHandle(outWrite); CloseHandle(inRead); CloseHandle(nullHandle);
    if(!ok) { CloseHandle(outRead); CloseHandle(inWrite); Status(L"Не удалось запустить встроенный Python Piper TTS."); return false; }
    g_piperInput=inWrite; g_piperOutput=outRead; g_piperProcess=pi;
    return true;
}
bool WritePipeAll(HANDLE pipe,const void* data,DWORD size) {
    const auto* bytes=static_cast<const uint8_t*>(data);
    while(size) {
        DWORD written=0;
        if(!WriteFile(pipe,bytes,size,&written,nullptr)||written==0) return false;
        bytes+=written; size-=written;
    }
    return true;
}
bool ReadPipeAll(HANDLE pipe,void* data,DWORD size) {
    auto* bytes=static_cast<uint8_t*>(data);
    while(size) {
        DWORD received=0;
        if(!ReadFile(pipe,bytes,size,&received,nullptr)||received==0) return false;
        bytes+=received; size-=received;
    }
    return true;
}
void StopPiperProcess() {
    if(g_piperInput) { CloseHandle(g_piperInput); g_piperInput=nullptr; }
    if(g_piperProcess.hProcess) {
        if(WaitForSingleObject(g_piperProcess.hProcess,3000)==WAIT_TIMEOUT) TerminateProcess(g_piperProcess.hProcess,1);
        WaitForSingleObject(g_piperProcess.hProcess,1000);
        CloseHandle(g_piperProcess.hProcess); g_piperProcess.hProcess=nullptr;
    }
    if(g_piperProcess.hThread) { CloseHandle(g_piperProcess.hThread); g_piperProcess.hThread=nullptr; }
    if(g_piperOutput) { CloseHandle(g_piperOutput); g_piperOutput=nullptr; }
}
bool SynthesizeAndPlay(const std::wstring& text) {
    if(!StartPiperProcess()) return false;
    const bool female=VoiceModel(text).filename().wstring().find(L"irina")!=std::wstring::npos;
    const int utf8Size=WideCharToMultiByte(CP_UTF8,0,text.c_str(),static_cast<int>(text.size()),nullptr,0,nullptr,nullptr);
    if(utf8Size<=0) return false;
    std::string utf8(static_cast<size_t>(utf8Size),'\0');
    WideCharToMultiByte(CP_UTF8,0,text.c_str(),static_cast<int>(text.size()),utf8.data(),utf8Size,nullptr,nullptr);
    std::string request=(female?"F\t":"M\t")+utf8+"\n";
    if(!WritePipeAll(g_piperInput,request.data(),static_cast<DWORD>(request.size()))) {
        StopPiperProcess(); return false;
    }
    uint32_t wavSize=0;
    if(!ReadPipeAll(g_piperOutput,&wavSize,sizeof(wavSize))||wavSize<44||wavSize>64u*1024u*1024u) {
        Status(L"Ошибка получения аудио от Piper TTS."); StopPiperProcess(); return false;
    }
    std::vector<uint8_t> wav(wavSize);
    if(!ReadPipeAll(g_piperOutput,wav.data(),wavSize)) {
        Status(L"Не удалось получить аудиобуфер Piper TTS."); StopPiperProcess(); return false;
    }
    if(!PlaySoundW(reinterpret_cast<LPCWSTR>(wav.data()),nullptr,SND_MEMORY|SND_SYNC|SND_NODEFAULT)) {
        Status(L"Ошибка воспроизведения аудио Piper TTS.");
        return false;
    }
    return true;
}
void AudioWorker() {
    for(;;) {
        std::wstring text;
        {
            std::unique_lock<std::mutex> lock(g_audioMutex);
            g_audioReady.wait(lock,[]{return g_audioStopping.load()||!g_audioQueue.empty();});
            if(g_audioStopping.load()&&g_audioQueue.empty()) break;
            text=std::move(g_audioQueue.front()); g_audioQueue.pop_front();
        }
        if(!g_isPaused) SynthesizeAndPlay(text);
    }
    StopPiperProcess();
}
bool Speak(const std::wstring& text) {
    if(g_isPaused||text.empty()||AlreadySpoken(text)) return false;
    g_lastText=text;
    { std::lock_guard<std::mutex> lock(g_audioMutex); g_audioQueue.push_back(text); }
    g_audioReady.notify_one();
    return true;
}
std::wstring CleanOcrLine(std::wstring value) {
    std::wstring clean;
    for(wchar_t c:value) {
        if(c==L'|'||c==L'_'||c==L'~'||c==L'*'||c==L'='||c==L'/'||c==L'\\'||c==L'^') continue;
        clean.push_back(c);
    }
    std::wistringstream words(clean);
    std::wstring word, out;
    while(words>>word) {
        if(word.size()==1 && iswalpha(word[0]) &&
           word!=L"я"&&word!=L"Я"&&word!=L"и"&&word!=L"И"&&word!=L"а"&&word!=L"А"&&
           word!=L"в"&&word!=L"В"&&word!=L"к"&&word!=L"К"&&word!=L"с"&&word!=L"С"&&
           word!=L"о"&&word!=L"О"&&word!=L"у"&&word!=L"У") continue;
        if(!out.empty()) out+=L" ";
        out+=word;
    }
    return out;
}
std::wstring PrepareSpeechText(const std::wstring& raw) {
    std::wistringstream input(raw);
    std::wstring line, block, result;
    auto flushBlock=[&]() {
        while(!block.empty() && iswspace(block.back())) block.pop_back();
        if(block.empty()) return;
        for(size_t i=0;i<block.size();) {
            if(block[i]==L' ' && i+1<block.size() &&
               (block[i+1]==L'.'||block[i+1]==L','||block[i+1]==L'!'||block[i+1]==L'?'||block[i+1]==L':'||block[i+1]==L';')) {
                block.erase(i,1); continue;
            }
            if((block[i]==L'.' && i+1<block.size() && block[i+1]==L'.') ||
               (block[i]==L'!' && i+1<block.size() && block[i+1]==L'!')) {
                block.erase(i,1); continue;
            }
            ++i;
        }
        if(!result.empty()) result+=L"\n\n";
        result+=block;
        block.clear();
    };
    while(std::getline(input,line)) {
        if(line.empty()) { flushBlock(); continue; }
        line=CleanOcrLine(line);
        if(line.empty()) continue;
        if(!block.empty()) {
            while(!block.empty() && iswspace(block.back())) block.pop_back();
            if(!block.empty() && block.back()==L'-') block.pop_back();
            else block+=L" ";
        }
        block+=line;
    }
    flushBlock();
    return result;
}
void SpeakRecognized(const std::wstring& raw) {
    const std::wstring prepared=PrepareSpeechText(raw);
    size_t start=0, spoken=0, blocks=0;
    while(start<prepared.size()) {
        size_t end=prepared.find(L"\n\n",start);
        if(end==std::wstring::npos) end=prepared.size();
        std::wstring block=prepared.substr(start,end-start);
        if(!block.empty()) {
            ++blocks;
            if(Speak(block)) ++spoken;
        }
        if(end==prepared.size()) break;
        start=end+2;
    }
    std::wstring preview=prepared;
    for(auto& c:preview) if(c==L'\n'||c==L'\r') c=L' ';
    if(preview.size()>20) preview.resize(20);
    std::wstring status=L"OCR: найдено "+std::to_wstring(blocks)+L" блоков (\""+preview+L"\")";
    status+=spoken?L" — поставлено в очередь: "+std::to_wstring(spoken):L" — повторы пропущены";
    Status(status);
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
    struct OcrLineData { std::wstring text; double left,top,right,bottom; };
    std::vector<OcrLineData> ordered;
    for(auto const& line:result.Lines()) {
        std::wstring t=line.Text().c_str();
        size_t letters=0; for(wchar_t c:t) if(iswalpha(c)) ++letters;
        if(letters<2) continue;
        OcrLineData item{}; bool hasBounds=false;
        for(auto const& word:line.Words()) {
            const auto bounds=word.BoundingRect();
            if(!hasBounds) {
                item.left=bounds.X; item.top=bounds.Y;
                item.right=bounds.X+bounds.Width; item.bottom=bounds.Y+bounds.Height;
                hasBounds=true;
            } else {
                item.left=(std::min)(item.left,static_cast<double>(bounds.X));
                item.top=(std::min)(item.top,static_cast<double>(bounds.Y));
                item.right=(std::max)(item.right,static_cast<double>(bounds.X+bounds.Width));
                item.bottom=(std::max)(item.bottom,static_cast<double>(bounds.Y+bounds.Height));
            }
        }
        if(hasBounds) { item.text=std::move(t); ordered.push_back(std::move(item)); }
    }
    std::sort(ordered.begin(),ordered.end(),[](const OcrLineData& a,const OcrLineData& b) {
        if(a.top!=b.top) return a.top<b.top;
        return a.left<b.left;
    });
    std::wstring out;
    double previousBottom=-1, previousRight=-1, previousY=-1, previousHeight=0;
    for(const auto& line:ordered) {
        const double height=line.bottom-line.top;
        if(previousBottom>=0) {
            const double verticalGap=line.top-previousBottom;
            const double horizontalGap=line.left-previousRight;
            const double lineHeight=(std::max)(height,previousHeight);
            const bool newBubble=verticalGap>(std::max)(12.0,lineHeight*1.45) ||
                (line.top-previousY<lineHeight*0.6 && horizontalGap>lineHeight*1.5);
            out+=newBubble?L"\n\n":L"\n";
        }
        out+=line.text;
        previousBottom=line.bottom;
        previousRight=line.right;
        previousY=line.top;
        previousHeight=height;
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
    std::wstring merged=first;
    size_t start=0;
    while(start<second.size()) {
        size_t end=second.find(L"\n\n",start);
        if(end==std::wstring::npos) end=second.size();
        const std::wstring block=second.substr(start,end-start);
        const std::wstring key=NormalizePhrase(block);
        if(!key.empty() && NormalizePhrase(merged).find(key)==std::wstring::npos) {
            if(!merged.empty()) merged+=L"\n\n";
            merged+=block;
        }
        if(end==second.size()) break;
        start=end+2;
    }
    return merged;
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
            if(!text.empty()) SpeakRecognized(text);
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
              const apiEntry=performance.getEntriesByType('resource').map(x=>x.name).reverse().find(u=>/api\.cdnlibs\.org\/api\/manga\/.+\/chapter\?/.test(u));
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
                        const path=String(p.url).replace(/^\/+/, '');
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
                      const UINT cropX=(std::min)(24u,page.GetWidth()/8), cropTop=(std::min)(140u,page.GetHeight()/4);
                      const UINT cropW=page.GetWidth()-cropX*2, cropH=page.GetHeight()-cropTop;
                      Bitmap pageCrop(cropW,cropH,PixelFormat32bppARGB);
                      Graphics cropGraphics(&pageCrop);
                      cropGraphics.DrawImage(&page,Rect(0,0,cropW,cropH),static_cast<INT>(cropX),static_cast<INT>(cropTop),static_cast<INT>(cropW),static_cast<INT>(cropH),UnitPixel);
                      const std::wstring combined=RecognizeTwoPass(pageCrop);
                      if(!combined.empty()) SpeakRecognized(combined);
                      else Status(L"Текст на видимой области страницы не обнаружен.");
                      g_capturePending=false;
                      return S_OK;
                    } catch(...) { g_capturePending=false; Status(L"Ошибка распознавания текста на снимке."); return S_OK; }
                  }).Get());
              if(FAILED(captureHr)) { g_capturePending=false; Status(L"Ошибка захвата изображения комикса."); }
              return S_OK;
            }).Get());
        if(FAILED(hr)) { g_capturePending=false; Status(L"Не удалось запустить захват страницы."); }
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
    if(g_voiceSelector) MoveWindow(g_voiceSelector,22,354,180,220,TRUE);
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
        CreateWindowW(L"STATIC",L"Голос Piper TTS",WS_CHILD|WS_VISIBLE,22,320,190,30,h,nullptr,nullptr,nullptr);
        g_voiceSelector=CreateWindowW(L"COMBOBOX",L"Автоопределение",WS_CHILD|WS_VISIBLE|WS_VSCROLL|CBS_DROPDOWNLIST,22,354,180,90,h,(HMENU)ID_VOICE,nullptr,nullptr);
        SendMessageW(g_voiceSelector,CB_ADDSTRING,0,(LPARAM)L"Автоопределение");
        SendMessageW(g_voiceSelector,CB_ADDSTRING,0,(LPARAM)L"Женский голос");
        SendMessageW(g_voiceSelector,CB_ADDSTRING,0,(LPARAM)L"Мужской голос");
        SendMessageW(g_voiceSelector,CB_SETCURSEL,0,0);
        CreateWindowW(L"STATIC",L"Оффлайн-озвучивание",WS_CHILD|WS_VISIBLE,22,392,190,30,h,nullptr,nullptr,nullptr);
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
        case ID_READ: g_spokenHistory.clear(); ReadCurrent(); break;
        case ID_VOICE: if(HIWORD(w)==CBN_SELCHANGE&&g_voiceSelector) g_voiceMode=static_cast<int>(SendMessageW(g_voiceSelector,CB_GETCURSEL,0,0)); break;
        case ID_PAUSE:
            g_isPaused=!g_isPaused;
            if(g_isPaused) {
                { std::lock_guard<std::mutex> lock(g_audioMutex); g_audioQueue.clear(); }
                PlaySoundW(nullptr,nullptr,SND_PURGE);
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
    case WM_DESTROY: KillTimer(h,1); { std::lock_guard<std::mutex> lock(g_audioMutex); g_audioQueue.clear(); } g_audioStopping=true; g_audioReady.notify_all(); if(g_audioWorker.joinable()) g_audioWorker.join(); if(g_controller) g_controller->Close(); if(g_uiFont) DeleteObject(g_uiFont); if(g_darkBrush) DeleteObject(g_darkBrush); if(g_panelBrush) DeleteObject(g_panelBrush); if(g_sidebarBrush) DeleteObject(g_sidebarBrush); if(g_accentBrush) DeleteObject(g_accentBrush); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GdiplusStartupInput gd; GdiplusStartup(&g_gdiplus,&gd,nullptr);
    winrt::init_apartment(apartment_type::single_threaded);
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
    if(!window) { winrt::uninit_apartment(); GdiplusShutdown(g_gdiplus); return 1; }
    g_audioWorker=std::thread(AudioWorker);
    ShowWindow(window,show); UpdateWindow(window);
    MSG msg{}; while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    GdiplusShutdown(g_gdiplus); winrt::uninit_apartment(); return 0;
}
