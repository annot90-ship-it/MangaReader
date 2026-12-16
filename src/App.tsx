import React, { useEffect, useRef, useState } from 'react';
import { TopBar, type ActiveTab } from './components/TopBar';
import { ReaderWorkspace } from './components/ReaderWorkspace';
import { AiAuditView } from './components/AiAuditView';
import { StyleShowcaseView } from './components/StyleShowcaseView';
import { LibraryView } from './components/LibraryView';
import { DEMO_SERIES } from './data/demoSeries';
import type { BubbleOverlay, ComicPage, ComicSeries } from './types/manga';

const PROGRESS_STORAGE_KEY = 'mangareader_progress_v1';
const THEME_STORAGE_KEY = 'mangareader_theme_v1';

export function App() {
  const [activeTab, setActiveTab] = useState<ActiveTab>('reader');
  const [seriesList, setSeriesList] = useState<ComicSeries[]>(DEMO_SERIES);
  const [selectedSeriesId, setSelectedSeriesId] = useState<string>(DEMO_SERIES[0].id);
  const [pageIndex, setPageIndex] = useState<number>(0);

  const [isDark, setIsDark] = useState<boolean>(() => {
    try {
      return localStorage.getItem(THEME_STORAGE_KEY) === 'dark';
    } catch {
      return false;
    }
  });

  const [progressMap, setProgressMap] = useState<Record<string, number>>(() => {
    try {
      const raw = localStorage.getItem(PROGRESS_STORAGE_KEY);
      return raw ? (JSON.parse(raw) as Record<string, number>) : {};
    } catch {
      return {};
    }
  });

  const fileInputRef = useRef<HTMLInputElement | null>(null);

  useEffect(() => {
    const root = document.documentElement;
    if (isDark) root.classList.add('dark');
    else root.classList.remove('dark');
    try {
      localStorage.setItem(THEME_STORAGE_KEY, isDark ? 'dark' : 'light');
    } catch {
      // Ignore storage quota errors
    }
  }, [isDark]);

  const updateProgress = (seriesId: string, nextPage: number) => {
    setPageIndex(nextPage);
    setProgressMap((prev) => {
      const updated = { ...prev, [seriesId]: nextPage };
      try {
        localStorage.setItem(PROGRESS_STORAGE_KEY, JSON.stringify(updated));
      } catch {
        // Ignore storage quota errors
      }
      return updated;
    });
  };

  const handleUpdatePageBubbles = (
    seriesId: string,
    pageId: string,
    bubbles: BubbleOverlay[]
  ) => {
    setSeriesList((prev) =>
      prev.map((series) =>
        series.id !== seriesId
          ? series
          : {
              ...series,
              pages: series.pages.map((p) =>
                p.id === pageId ? { ...p, bubbles } : p
              ),
            }
      )
    );
  };

  const handleUploadFiles = (e: React.ChangeEvent<HTMLInputElement>) => {
    const files = e.target.files;
    if (!files || files.length === 0) return;

    const newPages: ComicPage[] = Array.from(files).map((file, idx) => ({
      id: `upload-${Date.now()}-${idx}`,
      title: file.name,
      imageSrc: URL.createObjectURL(file),
      caption: 'Загруженная пользователем страница',
    }));

    const customId = `custom-${Date.now()}`;
    const customSeries: ComicSeries = {
      id: customId,
      title:
        files.length === 1
          ? files[0].name.replace(/\.[^.]+$/, '')
          : `Загруженная глава (${files.length} стр.)`,
      nativeTitle: 'Локальные файлы',
      origin: 'custom',
      originLabel: 'Пользовательский импорт',
      direction: 'vertical',
      defaultLang: 'rus',
      description:
        'Страницы, загруженные с устройства для проверки мультиязычного OCR и озвучивания.',
      pages: newPages,
    };

    setSeriesList((prev) => [customSeries, ...prev]);
    setSelectedSeriesId(customId);
    updateProgress(customId, 0);
    setActiveTab('reader');
    e.target.value = '';
  };

  return (
    <div className="min-h-screen bg-[#FAF8F5] text-[#181615] dark:bg-[#0D0E12] dark:text-[#F2EFE9]">
      <input
        ref={fileInputRef}
        type="file"
        accept="image/png,image/jpeg,image/webp,image/bmp"
        multiple
        onChange={handleUploadFiles}
        className="hidden"
      />

      <TopBar
        activeTab={activeTab}
        onSelectTab={setActiveTab}
        onTriggerUpload={() => fileInputRef.current?.click()}
      />

      <main>
        {activeTab === 'reader' && (
          <ReaderWorkspace
            seriesList={seriesList}
            selectedSeriesId={selectedSeriesId}
            onSelectSeries={(id) => {
              setSelectedSeriesId(id);
              setPageIndex(progressMap[id] ?? 0);
            }}
            pageIndex={pageIndex}
            onChangePage={(idx) => updateProgress(selectedSeriesId, idx)}
            onUpdatePageBubbles={handleUpdatePageBubbles}
            isDark={isDark}
            onToggleDark={() => setIsDark((d) => !d)}
          />
        )}

        {activeTab === 'audit' && <AiAuditView />}

        {activeTab === 'style' && (
          <StyleShowcaseView onGoToReader={() => setActiveTab('reader')} />
        )}

        {activeTab === 'library' && (
          <LibraryView
            seriesList={seriesList}
            progressMap={progressMap}
            onOpenSeries={(id, pg) => {
              setSelectedSeriesId(id);
              setPageIndex(pg);
              setActiveTab('reader');
            }}
            onTriggerUpload={() => fileInputRef.current?.click()}
          />
        )}
      </main>
    </div>
  );
}

export default App;
