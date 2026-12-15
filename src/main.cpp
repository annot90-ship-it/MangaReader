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
#include <cwctype>
#include <iostream>
#include <mutex>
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
    std::atomic<bool> g_paused{ false };
    std::atomic<bool> g_stopWorker{ false };
    std::mutex g_resultMutex;
    std::wstring g_pendingSpeech;
    std::wstring g_workerError;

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

    std::wstring RecognizeText(const std::vector<std::uint8_t>& pixels, UINT width, UINT height,
        const OcrEngine& engine)
    {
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
            const auto words = line.Words();
            if (words.Size() == 0)
                continue;

            auto bounds = words.GetAt(0).BoundingRect();
            for (std::uint32_t i = 1; i < words.Size(); ++i)
            {
                const auto wordBounds = words.GetAt(i).BoundingRect();
                const float left = (std::min)(bounds.X, wordBounds.X);
                const float top = (std::min)(bounds.Y, wordBounds.Y);
                const float right = (std::max)(bounds.X + bounds.Width, wordBounds.X + wordBounds.Width);
                const float bottom = (std::max)(bounds.Y + bounds.Height, wordBounds.Y + wordBounds.Height);
                bounds.X = left;
                bounds.Y = top;
                bounds.Width = right - left;
                bounds.Height = bottom - top;
            }

            if (lineText.size() < 3 || bounds.Height < 8.0f || bounds.Width < 10.0f)
                continue;

            std::size_t letters = 0;
            for (wchar_t ch : lineText)
                if (std::iswalpha(ch))
                    ++letters;

            if (letters < 2 || letters * 2 < lineText.size())
                continue;

            if (!text.empty())
                text += L"\n";
            text += lineText;
        }
        return text;
    }

    void OcrWorker()
    {
        try
        {
            winrt::init_apartment(apartment_type::multi_threaded);
            auto engine = OcrEngine::TryCreateFromUserProfileLanguages();
            if (!engine)
                throw hresult_error(E_FAIL, L"Windows OCR engine is unavailable. Install a supported OCR language in Windows.");

            auto processedScroll = g_scrollCounter.load();
            while (!g_stopWorker.load())
            {
                if (g_paused.load())
                {
                    processedScroll = g_scrollCounter.load();
                    std::this_thread::sleep_for(std::chrono::milliseconds(80));
                    continue;
                }

                const auto currentScroll = g_scrollCounter.load();
                if (currentScroll == processedScroll)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(40));
                    continue;
                }

                std::this_thread::sleep_for(std::chrono::milliseconds(300));
                processedScroll = g_scrollCounter.load();
                if (g_paused.load() || g_stopWorker.load())
                    continue;

                UINT width = 0, height = 0;
                const auto pixels = CaptureScreen(width, height);
                const auto recognized = RecognizeText(pixels, width, height, engine);
                if (!recognized.empty())
                {
                    std::lock_guard<std::mutex> lock(g_resultMutex);
                    g_pendingSpeech = recognized;
                }
            }
            winrt::uninit_apartment();
        }
        catch (const hresult_error& error)
        {
            std::lock_guard<std::mutex> lock(g_resultMutex);
            g_workerError = error.message().c_str();
        }
        catch (...)
        {
            std::lock_guard<std::mutex> lock(g_resultMutex);
            g_workerError = L"Unknown OCR worker error.";
        }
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

        std::thread ocrThread(OcrWorker);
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
                g_paused = true;
                speech.Stop();
                std::lock_guard<std::mutex> lock(g_resultMutex);
                g_pendingSpeech.clear();
            }
            if (GetAsyncKeyState(VK_F7) & 1)
            {
                paused = false;
                g_paused = false;
            }

            std::wstring textToSpeak;
            std::wstring workerError;
            {
                std::lock_guard<std::mutex> lock(g_resultMutex);
                if (!paused)
                    textToSpeak.swap(g_pendingSpeech);
                workerError.swap(g_workerError);
            }

            if (!workerError.empty())
                std::wcerr << L"MangaReader OCR error: " << workerError << L"\n";
            if (!textToSpeak.empty() && !paused)
                speech.Speak(textToSpeak);

            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }

        g_stopWorker = true;
        if (ocrThread.joinable())
            ocrThread.join();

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
