import React, { useState } from 'react';
import { ArrowRight } from 'lucide-react';

interface StyleShowcaseViewProps {
  onGoToReader: () => void;
}

export const StyleShowcaseView: React.FC<StyleShowcaseViewProps> = ({
  onGoToReader,
}) => {
  const [previewTheme, setPreviewTheme] = useState<'paper' | 'sumi'>('paper');

  return (
    <div className="mx-auto max-w-[1280px] px-6 py-8">
      <div className="border-b border-[#E5E0D8] pb-6 dark:border-[#23262F]">
        <div className="text-xs font-medium text-[#6B655E] dark:text-[#9CA3AF]">
          Сравнение визуального языка · Win32 Prototype vs Neo-Editorial Studio
        </div>
        <h1 className="mt-2 font-editorial text-4xl font-semibold tracking-tight text-[#181615] dark:text-[#F2EFE9] text-balance">
          Переосмысление интерфейса в современном издательском стиле
        </h1>
        <p className="mt-3 max-w-3xl text-sm leading-relaxed text-[#4A453F] dark:text-[#D1D5DB]">
          Исходное окно в <span className="font-mono-tabular text-xs">src/main.cpp</span>{' '}
          использовало плотный тёмно-синий фон, стандартные элементы Win32 без адаптивности и
          фиксированную сетку. Новый дизайн строится на эстетике японско-корейского печатного
          издания: чистые поля, чёткая иерархия шрифтов и фокусный акцент киновари.
        </p>
      </div>

      {/* Side-by-side interactive comparison */}
      <div className="mt-8 grid grid-cols-1 gap-8 lg:grid-cols-2">
        {/* BEFORE: Legacy Win32 reconstruction */}
        <section className="rounded-xl border border-[#E5E0D8] bg-[#FAF8F5] p-5 dark:border-[#23262F] dark:bg-[#15171E]">
          <div className="flex items-center justify-between text-xs text-[#6B655E] dark:text-[#9CA3AF]">
            <span>Было · Win32 GDI+ (src/main.cpp)</span>
            <span className="font-mono-tabular">RGB(16,19,27) · #6F56D6</span>
          </div>
          <h2 className="mt-1.5 text-lg font-semibold text-[#181615] dark:text-[#F2EFE9]">
            Устаревшая десктопная оболочка
          </h2>

          {/* Faithful schematic reconstruction of WndProc Win32 layout */}
          <div className="mt-4 overflow-hidden rounded-lg border border-[#2B3342] bg-[#10131B] text-[#E0E5EE] shadow-xs">
            <div className="flex h-[320px]">
              {/* Fixed 224px Sidebar */}
              <div className="w-36 shrink-0 bg-[#161B25] p-3 text-[11px]">
                <div className="font-bold tracking-wider text-[#BFC7D8]">MANGAREADER</div>
                <div className="text-[9px] text-[#BFC7D8]/70">ЧИТАЛЬНАЯ СТУДИЯ</div>
                <div className="mt-4 space-y-1.5">
                  <div className="rounded bg-[#2B3342] px-2 py-1 text-center text-[10px]">
                    Библиотека манхвы
                  </div>
                  <div className="rounded bg-[#2B3342] px-2 py-1 text-center text-[10px]">
                    Онлайн-читалка
                  </div>
                  <div className="rounded bg-[#2B3342] px-2 py-1 text-center text-[10px]">
                    Локальные страницы
                  </div>
                </div>
                <div className="mt-4 text-[10px] text-[#BFC7D8]">Голос Piper TTS</div>
                <div className="mt-1 rounded border border-[#2B3342] bg-[#1F2633] px-2 py-1 text-[10px]">
                  Автоопределение ▾
                </div>
              </div>

              {/* Right Content */}
              <div className="flex flex-1 flex-col">
                <div className="bg-[#1F2633] p-2.5">
                  <div className="flex gap-1.5">
                    <div className="flex-1 truncate rounded border border-[#3A4355] bg-[#10131B] px-2 py-1 text-[10px]">
                      https://mangalib.me/...
                    </div>
                    <div className="rounded bg-[#2B3342] px-2 py-1 text-[10px]">Открыть</div>
                  </div>
                  <div className="mt-2 flex items-center gap-1.5">
                    <div className="rounded bg-[#6F56D6] px-2.5 py-1 text-[10px] font-semibold text-white">
                      Читать
                    </div>
                    <div className="rounded bg-[#2B3342] px-2 py-1 text-[10px]">Пауза</div>
                    <div className="rounded bg-[#2B3342] px-2 py-1 text-[10px]">Назад</div>
                    <div className="rounded bg-[#2B3342] px-2 py-1 text-[10px]">Далее</div>
                  </div>
                </div>

                {/* Overlapping WM_PAINT bug demonstration */}
                <div className="relative flex flex-1 items-center justify-center bg-[#10131B] p-4">
                  <div className="h-36 w-28 border border-dashed border-[#F87171]/60 bg-[#1F2633] p-2 text-center text-[10px] text-[#9CA3AF]">
                    WM_PAINT (y=82)
                    <div className="mt-3 text-[9px] text-[#F87171]">
                      Перекрывается сайдбаром (224px) и шапкой (118px)
                    </div>
                  </div>
                </div>
              </div>
            </div>
          </div>

          <ul className="mt-4 space-y-2 text-xs text-[#4A453F] dark:text-[#D1D5DB]">
            <li>· Жёсткие пиксельные координаты в Layout() — минимальное окно зажато 1100×700.</li>
            <li>· Системный шрифт Segoe UI -16px без контрастной иерархии заголовков.</li>
            <li>· Нет отображения найденных OCR-облачков и порядка чтения на странице.</li>
          </ul>
        </section>

        {/* AFTER: Modern Neo-Editorial Style */}
        <section className="rounded-xl border border-[#E5E0D8] bg-[#FAF8F5] p-5 dark:border-[#23262F] dark:bg-[#15171E]">
          <div className="flex items-center justify-between text-xs text-[#6B655E] dark:text-[#9CA3AF]">
            <span>Стало · Neo-Editorial Print Studio</span>
            <div className="flex items-center gap-1 rounded-md border border-[#E5E0D8] p-0.5 dark:border-[#23262F]">
              <button
                type="button"
                onClick={() => setPreviewTheme('paper')}
                className={`rounded px-2 py-0.5 text-[11px] font-medium ${
                  previewTheme === 'paper'
                    ? 'bg-[#181615] text-white dark:bg-[#F2EFE9] dark:text-[#181615]'
                    : ''
                }`}
              >
                Васи-бумага
              </button>
              <button
                type="button"
                onClick={() => setPreviewTheme('sumi')}
                className={`rounded px-2 py-0.5 text-[11px] font-medium ${
                  previewTheme === 'sumi'
                    ? 'bg-[#181615] text-white dark:bg-[#D9381E] dark:text-white'
                    : ''
                }`}
              >
                Тушь Sumi
              </button>
            </div>
          </div>
          <h2 className="mt-1.5 text-lg font-semibold text-[#181615] dark:text-[#F2EFE9]">
            Современная читальная студия
          </h2>

          {/* Mini Modern Studio Preview */}
          <div
            className={`mt-4 overflow-hidden rounded-lg border transition-colors ${
              previewTheme === 'paper'
                ? 'border-[#E5E0D8] bg-[#FAF8F5] text-[#181615]'
                : 'border-[#23262F] bg-[#0D0E12] text-[#F2EFE9]'
            }`}
          >
            <div
              className={`flex items-center justify-between border-b px-4 py-2.5 ${
                previewTheme === 'paper' ? 'border-[#E5E0D8]' : 'border-[#23262F]'
              }`}
            >
              <span className="font-editorial text-base font-semibold">MangaReader</span>
              <span className="text-[11px] opacity-70">Читалка · Аудит ИИ · Библиотека</span>
              <span className="rounded bg-[#D9381E] px-2.5 py-1 text-[10px] font-semibold text-white">
                Загрузить
              </span>
            </div>

            <div className="grid h-[274px] grid-cols-12 gap-3 p-3">
              <div
                className={`col-span-3 rounded-md border p-2.5 text-[10px] ${
                  previewTheme === 'paper'
                    ? 'border-[#E5E0D8] bg-[#F3EFE8]'
                    : 'border-[#23262F] bg-[#15171E]'
                }`}
              >
                <div className="font-semibold">Пепел Сеула</div>
                <div className="mt-0.5 opacity-70">Манхва · Стр. 1</div>
                <div className="mt-3 font-semibold opacity-70">Клинок Тишины</div>
                <div className="mt-0.5 opacity-60">Манга · RTL</div>
              </div>

              <div
                className={`col-span-5 flex items-center justify-center rounded-md border p-2 ${
                  previewTheme === 'paper'
                    ? 'border-[#E5E0D8] bg-[#EBE6DC]'
                    : 'border-[#23262F] bg-[#090A0D]'
                }`}
              >
                <div className="relative h-48 w-36 overflow-hidden rounded border border-black/15 bg-white shadow-xs">
                  <img
                    src="/src/assets/images/manga_dojo_duel_1797402191461.jpg"
                    alt="Превью страницы манги"
                    referrerPolicy="no-referrer"
                    className="h-full w-full object-cover"
                  />
                  <div className="absolute right-2 top-2 rounded bg-[#D9381E] px-1.5 py-0.5 font-mono-tabular text-[9px] font-bold text-white">
                    1
                  </div>
                  <div className="absolute bottom-2 left-2 rounded bg-[#2563EB] px-1.5 py-0.5 font-mono-tabular text-[9px] font-bold text-white">
                    2
                  </div>
                </div>
              </div>

              <div
                className={`col-span-4 flex flex-col justify-between rounded-md border p-2.5 text-[10px] ${
                  previewTheme === 'paper'
                    ? 'border-[#E5E0D8] bg-[#FAF8F5]'
                    : 'border-[#23262F] bg-[#15171E]'
                }`}
              >
                <div>
                  <div className="font-semibold">Очередь реплик</div>
                  <div className="mt-2 rounded border border-[#D9381E]/40 p-1.5">
                    <span className="font-mono-tabular font-semibold text-[#D9381E]">#1</span>{' '}
                    «Не двигайся!»
                  </div>
                  <div className="mt-1.5 rounded border border-current/10 p-1.5 opacity-80">
                    <span className="font-mono-tabular font-semibold">#2</span> «Посмотрим...»
                  </div>
                </div>
                <div className="rounded bg-[#D9381E] py-1.5 text-center font-semibold text-white">
                  Распознать и озвучить
                </div>
              </div>
            </div>
          </div>

          <ul className="mt-4 space-y-2 text-xs text-[#4A453F] dark:text-[#D1D5DB]">
            <li>· Правило 60-30-10: тёплая бумага/тушь (60%), тонкие рамки 1px (30%), киноварь #D9381E (10%).</li>
            <li>· Типографика: Cormorant Garamond для названий глав + Plus Jakarta Sans + JetBrains Mono.</li>
            <li>· Интерактивные рамки бабблов показывают порядок озвучивания (RTL/LTR/Webtoon).</li>
          </ul>
        </section>
      </div>

      {/* Design System Tokens */}
      <div className="mt-10 rounded-xl border border-[#E5E0D8] bg-[#F3EFE8]/50 p-6 dark:border-[#23262F] dark:bg-[#15171E]">
        <div className="flex flex-wrap items-center justify-between gap-4">
          <div>
            <h3 className="text-base font-semibold text-[#181615] dark:text-[#F2EFE9]">
              Палитра и ключевые улучшения
            </h3>
            <p className="mt-1 text-xs text-[#6B655E] dark:text-[#9CA3AF]">
              Все цвета откалиброваны под комфортное длительное чтение манхвы и манги.
            </p>
          </div>
          <button
            type="button"
            onClick={onGoToReader}
            className="flex items-center gap-2 rounded-lg bg-[#D9381E] px-4 py-2 text-xs font-semibold text-white transition-colors hover:bg-[#B82D17]"
          >
            <span>Открыть в живой читалке</span>
            <ArrowRight className="h-3.5 w-3.5" />
          </button>
        </div>

        <div className="mt-5 grid grid-cols-2 gap-4 sm:grid-cols-4">
          {[
            { name: 'Бумага Васи', hex: '#FAF8F5', role: 'Дневной холст (60%)', darkText: true },
            { name: 'Тушь Sumi', hex: '#0D0E12', role: 'Ночной холст (60%)', darkText: false },
            { name: 'Тёплый штрих', hex: '#E5E0D8', role: 'Контуры 1px (30%)', darkText: true },
            { name: 'Киноварь Ханко', hex: '#D9381E', role: 'Фокусный акцент (10%)', darkText: false },
          ].map((swatch) => (
            <div
              key={swatch.hex}
              className="overflow-hidden rounded-lg border border-[#E5E0D8] dark:border-[#23262F]"
            >
              <div
                className="flex h-16 items-end p-2.5 font-mono-tabular text-xs font-semibold"
                style={{
                  backgroundColor: swatch.hex,
                  color: swatch.darkText ? '#181615' : '#FAF8F5',
                }}
              >
                {swatch.hex}
              </div>
              <div className="bg-[#FAF8F5] p-3 dark:bg-[#0D0E12]">
                <div className="text-xs font-semibold text-[#181615] dark:text-[#F2EFE9]">
                  {swatch.name}
                </div>
                <div className="mt-0.5 text-[11px] text-[#6B655E] dark:text-[#9CA3AF]">
                  {swatch.role}
                </div>
              </div>
            </div>
          ))}
        </div>
      </div>
    </div>
  );
};
