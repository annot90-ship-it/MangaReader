import React from 'react';
import { BookOpen, Upload } from 'lucide-react';
import type { ComicSeries } from '../types/manga';

interface LibraryViewProps {
  seriesList: ComicSeries[];
  progressMap: Record<string, number>;
  onOpenSeries: (seriesId: string, pageIdx: number) => void;
  onTriggerUpload: () => void;
}

export const LibraryView: React.FC<LibraryViewProps> = ({
  seriesList,
  progressMap,
  onOpenSeries,
  onTriggerUpload,
}) => {
  return (
    <div className="mx-auto max-w-[1200px] px-6 py-8">
      <div className="flex flex-wrap items-end justify-between gap-4 border-b border-[#E5E0D8] pb-6 dark:border-[#23262F]">
        <div>
          <div className="text-xs font-medium text-[#6B655E] dark:text-[#9CA3AF]">
            Локальная коллекция и прогресс чтения (localStorage)
          </div>
          <h1 className="mt-2 font-editorial text-4xl font-semibold tracking-tight text-[#181615] dark:text-[#F2EFE9]">
            Библиотека манхвы и манги
          </h1>
        </div>

        <button
          type="button"
          onClick={onTriggerUpload}
          className="flex items-center gap-2 rounded-lg border border-[#E5E0D8] bg-[#F3EFE8] px-4 py-2 text-sm font-medium text-[#181615] transition-colors hover:bg-[#E5E0D8] dark:border-[#23262F] dark:bg-[#15171E] dark:text-[#F2EFE9] dark:hover:bg-[#1E212B]"
        >
          <Upload className="h-4 w-4" />
          <span>Добавить свои страницы</span>
        </button>
      </div>

      <div className="mt-8 grid grid-cols-1 gap-6 sm:grid-cols-2 lg:grid-cols-3">
        {seriesList.map((series) => {
          const savedPage = progressMap[series.id] ?? 0;
          const safeSaved = Math.min(savedPage, Math.max(0, series.pages.length - 1));
          const cover = series.pages[0]?.imageSrc;

          return (
            <div
              key={series.id}
              className="group flex flex-col overflow-hidden rounded-xl border border-[#E5E0D8] bg-[#FAF8F5] transition-colors hover:border-[#181615]/30 dark:border-[#23262F] dark:bg-[#15171E] dark:hover:border-[#F2EFE9]/25"
            >
              <div className="relative aspect-[4/3] w-full overflow-hidden bg-[#EBE6DC] dark:bg-[#090A0D]">
                {cover ? (
                  <img
                    src={cover}
                    alt={series.title}
                    referrerPolicy="no-referrer"
                    className="h-full w-full object-cover transition-transform duration-200 group-hover:scale-[1.02]"
                  />
                ) : (
                  <div className="flex h-full items-center justify-center text-xs text-[#6B655E]">
                    Нет обложки
                  </div>
                )}
              </div>

              <div className="flex flex-1 flex-col justify-between p-5">
                <div>
                  <div className="flex flex-wrap items-center gap-1.5 text-xs text-[#6B655E] dark:text-[#9CA3AF]">
                    <span>{series.originLabel}</span>
                    <span aria-hidden="true">·</span>
                    <span>{series.nativeTitle}</span>
                  </div>
                  <h2 className="mt-1.5 text-lg font-semibold text-[#181615] dark:text-[#F2EFE9]">
                    {series.title}
                  </h2>
                  <p className="mt-2 line-clamp-2 text-xs leading-relaxed text-[#4A453F] dark:text-[#D1D5DB]">
                    {series.description}
                  </p>
                </div>

                <div className="mt-5 flex items-center justify-between border-t border-[#E5E0D8] pt-3.5 dark:border-[#23262F]">
                  <span className="font-mono-tabular text-xs text-[#6B655E] dark:text-[#9CA3AF]">
                    Стр. {safeSaved + 1} / {series.pages.length}
                  </span>
                  <button
                    type="button"
                    onClick={() => onOpenSeries(series.id, safeSaved)}
                    className="flex items-center gap-1.5 text-xs font-semibold text-[#D9381E] hover:underline"
                  >
                    <BookOpen className="h-3.5 w-3.5" />
                    <span>Читать</span>
                  </button>
                </div>
              </div>
            </div>
          );
        })}
      </div>
    </div>
  );
};
