#define NOMINMAX
#include <windows.h>
#include <sapi.h>
#include <wrl.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace winrt;
using winrt::Windows::Graphics::Imaging::BitmapAlphaMode;
using winrt::Windows::Graphics::Imaging::BitmapPixelFormat;
using winrt::Windows::Graphics::Imaging::SoftwareBitmap;
using winrt::Windows::Media::Ocr::OcrEngine;
using winrt::Windows::Storage::Streams::DataWriter;

namespace
{
    HHOOK g_mouseHook = nullptr;
    std::atomic<unsigned long long> g_scrollCounter{ 0 };

    LRESULT CALLBACK MouseHookProc(int code, WPARAM message, LPARAM data)
    {
        if (code == HC_ACTION && message == WM_MOUSEWHEEL)
            ++g_scrollCounter;
        return CallNextHookEx(g_mouseHook, code, message, data);
    }

    std::vector<std::uint8_t> CaptureScreen(UINT& width, UINT& height)
    {
        const int screenWidth = GetSystemMetrics(SM_CXSCREEN);
        const int screenHeight = GetSystemMetrics(SM_CYSCREEN);
        width = static_cast<UINT>(screenWidth);
        height = static_cast<UINT>(screenHeight);

        HDC screen = GetDC(nullptr);
        HDC memory = CreateCompatibleDC(screen);
        HBITMAP bitmap = CreateCompatibleBitmap(screen, screenWidth, screenHeight);
        HGDIOBJ oldBitmap = SelectObject(memory, bitmap);

        BitBlt(memory, 0, 0, screenWidth, screenHeight, screen, 0, 0, SRCCOPY | CAPTUREBLT);

        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = screenWidth;
        info.bmiHeader.biHeight = -screenHeight;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;

        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(screenWidth) * screenHeight * 4);
        GetDIBits(memory, bitmap, 0, screenHeight, pixels.data(), &info, DIB_RGB_COLORS);

        SelectObject(memory, oldBitmap);
        DeleteObject(bitmap);
        DeleteDC(memory);
        ReleaseDC(nullptr, screen);
        return pixels;
    }

    std::wstring RecognizeText(const std::vector<std::uint8_t>& pixels, UINT width, UINT height)
    {
        auto engine = OcrEngine::TryCreateFromUserProfileLanguages();
        if (!engine)
            throw hresult_error(E_FAIL, L"Windows OCR engine is unavailable. Install a supported OCR language in Windows.");

        DataWriter writer;
        writer.WriteBytes(array_view<std::uint8_t const>(pixels));
        auto buffer = writer.DetachBuffer();

        auto bitmap = SoftwareBitmap::CreateCopyFromBuffer(
            buffer, BitmapPixelFormat::Bgra8, width, height, BitmapAlphaMode::Ignore);

        auto result = engine.RecognizeAsync(bitmap).get();
        std::wstring text;
        for (const auto& line : result.Lines())
        {
            const std::wstring lineText = line.Text().c_str();
            if (!lineText.empty())
            {
                if (!text.empty())
                    text += L"\n";
                text += lineText;
            }
        }
        return text;
    }

    class Speech
    {
    public:
        Speech()
        {
            const HRESULT hr = CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL,
                IID_ISpVoice, reinterpret_cast<void**>(m_voice.put()));
            if (FAILED(hr))
                throw hresult_error(hr, L"Windows SAPI voice could not be initialized.");
        }

        void Speak(const std::wstring& text)
        {
            if (!text.empty())
                m_voice->Speak(text.c_str(), SPF_ASYNC | SPF_IS_NOT_XML, nullptr);
        }

        void Stop()
        {
            m_voice->Speak(L"", SPF_PURGEBEFORESPEAK, nullptr);
        }

    private:
        com_ptr<ISpVoice> m_voice;
    };
}

int wmain()
{
    try
    {
        SetProcessDPIAware();
        winrt::init_apartment(apartment_type::multi_threaded);
        Speech speech;

        g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, MouseHookProc, GetModuleHandleW(nullptr), 0);
        if (!g_mouseHook)
            throw hresult_error(HRESULT_FROM_WIN32(GetLastError()), L"Could not install mouse scroll hook.");

        const HWND console = GetConsoleWindow();
        if (console)
            ShowWindow(console, SW_MINIMIZE);

        std::wcout << L"MangaReader is running.\n"
            << L"Scroll the comic manually. F6: pause, F7: resume, Esc: exit.\n";

        unsigned long long lastScroll = g_scrollCounter.load();
        std::set<std::wstring> spokenLines;
        bool paused = false;

        while (!(GetAsyncKeyState(VK_ESCAPE) & 0x8000))
        {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }

            if (GetAsyncKeyState(VK_F6) & 1)
            {
                paused = true;
                speech.Stop();
            }
            if (GetAsyncKeyState(VK_F7) & 1)
                paused = false;

            const auto currentScroll = g_scrollCounter.load();
            if (!paused && currentScroll != lastScroll)
            {
                lastScroll = currentScroll;
                std::this_thread::sleep_for(std::chrono::milliseconds(250));

                UINT width = 0, height = 0;
                const auto pixels = CaptureScreen(width, height);
                const auto recognized = RecognizeText(pixels, width, height);

                std::size_t start = 0;
                while (start < recognized.size())
                {
                    const auto end = recognized.find(L'\n', start);
                    const auto line = recognized.substr(start,
                        end == std::wstring::npos ? std::wstring::npos : end - start);
                    if (!line.empty() && spokenLines.insert(line).second)
                        speech.Speak(line);
                    if (end == std::wstring::npos)
                        break;
                    start = end + 1;
                }
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(40));
        }

        speech.Stop();
        UnhookWindowsHookEx(g_mouseHook);
        g_mouseHook = nullptr;
        winrt::uninit_apartment();
        return 0;
    }
    catch (const hresult_error& error)
    {
        std::wcerr << L"MangaReader error: " << error.message().c_str() << L"\n";
        if (g_mouseHook)
            UnhookWindowsHookEx(g_mouseHook);
        return 1;
    }
    catch (...)
    {
        std::wcerr << L"Unknown MangaReader error.\n";
        if (g_mouseHook)
            UnhookWindowsHookEx(g_mouseHook);
        return 1;
    }
}
