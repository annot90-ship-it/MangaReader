import React, { useEffect, useRef, useState } from 'react';
import {
  ChevronLeft,
  ChevronRight,
  Eye,
  EyeOff,
  Moon,
  Pause,
  Play,
  ScanText,
  Sparkles,
  Square,
  Sun,
  Volume2,
} from 'lucide-react';
import type {
  BubbleOverlay,
  ComicSeries,
  OcrGroupedBlock,
  OcrLanguage,
  OcrRunResult,
  PipelineMode,
  ReadingDirection,
  VoiceMode,
} from '../types/manga';
import { renderPageToCanvas } from '../utils/canvasCompositor';
import { inventBubblesForPage, runComicOcr } from '../utils/ocrEngine';
import {
  getLowMemoryMode,
  setLowMemoryMode,
} from '../utils/piperOffline';
import {
  speakBlocks,
  stopAllSpeech,
  type TtsProgressInfo,
} from '../utils/ttsEngine';
import type { EmotionTone, SpeakerGender } from '../utils/voiceAi';
import {
  DEFAULT_VOICE_PROFILES,
  loadVoiceProfiles,
  saveVoiceProfiles,
  type VoiceProfilesMap,
  type VoiceRoleProfile,
} from '../utils/voiceProfiles';
import { VoiceTuningPanels } from './VoiceTuningPanels';

interface ReaderWorkspaceProps {
  seriesList: ComicSeries[];
  selectedSeriesId: string;
  onSelectSeries: (id: string) => void;
  pageIndex: number;
  onChangePage: (idx: number) => void;
  onUpdatePageBubbles: (
    seriesId: string,
    pageId: string,
    bubbles: BubbleOverlay[]
  ) => void;
  isDark: boolean;
  onToggleDark: () => void;
}

const LANG_OPTIONS: { value: OcrLanguage; label: string }[] = [
  { value: 'rus', label: 'Русский (rus)' },
  { value: 'kor', label: 'Корейский (한국어)' },
  { value: 'jpn', label: 'Японский (日本語)' },
  { value: 'chi_sim', label: 'Китайский (中文)' },
  { value: 'eng', label: 'English (eng)' },
];

const DIRECTION_OPTIONS: { value: ReadingDirection; label: string }[] = [
  { value: 'vertical', label: 'Манхва · Сверху вниз' },
  { value: 'rtl', label: 'Манга · Справа налево' },
  { value: 'ltr', label: 'Маньхуа · Слева направо' },
];

const EMOTION_LABELS: Record<EmotionTone, string> = {
  calm: 'Спокойно',
  intense: 'Напор / крик',
  question: 'Вопрос',
  suspense: 'Напряжение',
  narration: 'Рассказчик',
};

export const ReaderWorkspace: React.FC<ReaderWorkspaceProps> = ({
  seriesList,
  selectedSeriesId,
  onSelectSeries,
  pageIndex,
  onChangePage,
  onUpdatePageBubbles,
  isDark,
  onToggleDark,
}) => {
  const activeSeries =
    seriesList.find((s) => s.id === selectedSeriesId) || seriesList[0];
  const safePageIdx = Math.min(pageIndex, Math.max(0, activeSeries.pages.length - 1));
  const activePage = activeSeries.pages[safePageIdx];

  const [ocrLang, setOcrLang] = useState<OcrLanguage>(activeSeries.defaultLang);
  const [direction, setDirection] = useState<ReadingDirection>(activeSeries.direction);
  const [pipelineMode, setPipelineMode] = useState<PipelineMode>('fixed');
  const [contrastPreview, setContrastPreview] = useState<
    'normal' | 'legacy178' | 'adaptive'
  >('normal');
  const [showOverlay, setShowOverlay] = useState(true);
  const [voiceProfiles, setVoiceProfiles] = useState<VoiceProfilesMap>(() =>
    loadVoiceProfiles()
  );
  const [voiceMode, setVoiceMode] = useState<VoiceMode>('auto');
  const [expressiveMode, setExpressiveMode] = useState(true);
  const [lowRamMode, setLowRamMode] = useState<boolean>(() => getLowMemoryMode());
  const [speechRate, setSpeechRate] = useState(1.0);
  const [activeTestGender, setActiveTestGender] = useState<SpeakerGender | null>(null);

  const [isScanning, setIsScanning] = useState(false);
  const [scanProgress, setScanProgress] = useState(0);
  const [scanStatus, setScanStatus] = useState('Готово к распознаванию страницы');
  const [ttsError, setTtsError] = useState<string | null>(null);
  const [synthesizingBlockId, setSynthesizingBlockId] = useState<number | null>(null);
  const [downloadProgress, setDownloadProgress] = useState<TtsProgressInfo | null>(null);
  const [ocrResult, setOcrResult] = useState<OcrRunResult | null>(null);
  const [speakingBlockId, setSpeakingBlockId] = useState<number | null>(null);
  const [isSpeaking, setIsSpeaking] = useState(false);
  const [canvasDims, setCanvasDims] = useState({ width: 900, height: 1200 });
  const [canvasError, setCanvasError] = useState<string | null>(null);
  const [inventCounter, setInventCounter] = useState(0);

  const displayCanvasRef = useRef<HTMLCanvasElement | null>(null);
  const ocrCanvasRef = useRef<HTMLCanvasElement | null>(null);

  useEffect(() => {
    setDirection(activeSeries.direction);
    setOcrLang(activeSeries.defaultLang);
    setOcrResult(null);
    stopAllSpeech();
    setIsSpeaking(false);
    setSpeakingBlockId(null);
  }, [activeSeries.id, activeSeries.direction, activeSeries.defaultLang]);

  useEffect(() => {
    setOcrResult(null);
    stopAllSpeech();
    setIsSpeaking(false);
    setSpeakingBlockId(null);
  }, [activePage?.id]);

  useEffect(() => {
    let cancelled = false;
    setCanvasError(null);

    async function draw() {
      if (!activePage) return;
      try {
        const cleanCanvas = await renderPageToCanvas(activePage, ocrLang, 'normal');
        if (cancelled) return;
        ocrCanvasRef.current = cleanCanvas;

        const visualCanvas =
          contrastPreview === 'normal'
            ? cleanCanvas
            : await renderPageToCanvas(activePage, ocrLang, contrastPreview);
        if (cancelled) return;

        setCanvasDims({ width: visualCanvas.width, height: visualCanvas.height });
        const target = displayCanvasRef.current;
        if (target) {
          target.width = visualCanvas.width;
          target.height = visualCanvas.height;
          const ctx = target.getContext('2d');
          ctx?.drawImage(visualCanvas, 0, 0);
        }
      } catch (err) {
        if (!cancelled) {
          setCanvasError(
            err instanceof Error ? err.message : 'Ошибка отрисовки страницы'
          );
        }
      }
    }

    draw();
    return () => {
      cancelled = true;
    };
  }, [activePage, ocrLang, contrastPreview]);

  const handleRunOcrAndSpeak = async (autoSpeak: boolean) => {
    if (!activePage || !ocrCanvasRef.current || isScanning) return;
    setIsScanning(true);
    setScanProgress(0.1);
    setScanStatus('Подготовка кадра...');
    stopAllSpeech();
    setIsSpeaking(false);
    setSpeakingBlockId(null);

    try {
      const sourceForOcr =
        pipelineMode === 'legacy' && contrastPreview === 'legacy178'
          ? await renderPageToCanvas(activePage, ocrLang, 'legacy178')
          : ocrCanvasRef.current;

      const result = await runComicOcr({
        canvas: sourceForOcr,
        page: activePage,
        lang: ocrLang,
        direction,
        mode: pipelineMode,
        onProgress: (status, prog) => {
          setScanStatus(status);
          setScanProgress(prog);
        },
      });

      setOcrResult(result);
      if (result.groupedBlocks.length === 0) {
        setScanStatus('Текст не обнаружен (пустые поля отфильтрованы).');
      } else {
        setScanStatus(
          `Найдено реплик: ${result.groupedBlocks.length} · ${result.elapsedMs} мс`
        );
      }

      if (autoSpeak && result.groupedBlocks.length > 0) {
        setIsSpeaking(true);
        setActiveTestGender(null);
        setTtsError(null);
        speakBlocks({
          blocks: result.groupedBlocks,
          lang: ocrLang,
          voiceMode,
          rate: speechRate,
          voiceProfiles,
          expressiveMode,
          onSynthesizing: (id) => setSynthesizingBlockId(id),
          onDownloadProgress: (info) => setDownloadProgress(info),
          onBlockStart: (id) => setSpeakingBlockId(id),
          onError: (msg) => setTtsError(msg),
          onFinish: () => {
            setIsSpeaking(false);
            setSpeakingBlockId(null);
            setSynthesizingBlockId(null);
            setDownloadProgress(null);
          },
        });
      }
    } finally {
      setIsScanning(false);
      setScanProgress(1);
    }
  };

  const handleUpdateVoiceProfile = (gender: SpeakerGender, next: VoiceRoleProfile) => {
    setVoiceProfiles((prev) => {
      const updated = { ...prev, [gender]: next };
      saveVoiceProfiles(updated);
      return updated;
    });
  };

  const handleResetVoiceProfile = (gender: SpeakerGender) => {
    setVoiceProfiles((prev) => {
      const updated = { ...prev, [gender]: { ...DEFAULT_VOICE_PROFILES[gender] } };
      saveVoiceProfiles(updated);
      return updated;
    });
  };

  const handleResetAllVoiceProfiles = () => {
    const reset: VoiceProfilesMap = {
      female: { ...DEFAULT_VOICE_PROFILES.female },
      male: { ...DEFAULT_VOICE_PROFILES.male },
      neutral: { ...DEFAULT_VOICE_PROFILES.neutral },
    };
    setVoiceProfiles(reset);
    saveVoiceProfiles(reset);
  };

  const handleTestSingleRole = (gender: SpeakerGender, customText: string) => {
    setIsSpeaking(true);
    setActiveTestGender(gender);
    setTtsError(null);
    speakBlocks({
      blocks: [
        {
          id: 950,
          text: customText,
          gender,
          emotion: gender === 'neutral' ? 'narration' : 'intense',
        },
      ],
      lang: ocrLang,
      voiceMode: 'auto',
      rate: speechRate,
      voiceProfiles,
      expressiveMode,
      onSynthesizing: (id) => setSynthesizingBlockId(id),
      onDownloadProgress: (info) => setDownloadProgress(info),
      onBlockStart: () => setSpeakingBlockId(null),
      onError: (msg) => setTtsError(msg),
      onFinish: () => {
        setIsSpeaking(false);
        setActiveTestGender(null);
        setSynthesizingBlockId(null);
        setDownloadProgress(null);
      },
    });
  };

  const handleTestVoicePair = () => {
    setIsSpeaking(true);
    setActiveTestGender(null);
    setTtsError(null);
    speakBlocks({
      blocks: [
        {
          id: 900,
          text: 'Глава четырнадцатая. За пять минут до заката над древним городом сгустились сумерки.',
          gender: 'neutral',
          emotion: 'narration',
        },
        {
          id: 901,
          text: 'Ты опоздал на пятнадцать минут! Я думала, ты уже не придёшь.',
          gender: 'female',
          emotion: 'intense',
        },
        {
          id: 902,
          text: 'Дорогу перекрыли у самой башни... Пришлось прорываться через нижний квартал!',
          gender: 'male',
          emotion: 'intense',
        },
      ],
      lang: ocrLang,
      voiceMode: 'auto',
      rate: speechRate,
      voiceProfiles,
      expressiveMode,
      onSynthesizing: (id) => setSynthesizingBlockId(id),
      onDownloadProgress: (info) => setDownloadProgress(info),
      onBlockStart: () => setSpeakingBlockId(null),
      onError: (msg) => setTtsError(msg),
      onFinish: () => {
        setIsSpeaking(false);
        setActiveTestGender(null);
        setSynthesizingBlockId(null);
        setDownloadProgress(null);
      },
    });
  };

  const handleOverrideBlockGender = (blockId: number, nextGender: SpeakerGender) => {
    setOcrResult((prev) => {
      if (!prev) return prev;
      return {
        ...prev,
        groupedBlocks: prev.groupedBlocks.map((b) =>
          b.id === blockId
            ? { ...b, gender: nextGender, genderReason: 'Выбрано вручную' }
            : b
        ),
      };
    });
  };

  const handleInventDialogue = () => {
    if (!activePage) return;
    const nextCount = inventCounter + 1;
    setInventCounter(nextCount);
    const invented = inventBubblesForPage(activeSeries.origin, nextCount);
    onUpdatePageBubbles(activeSeries.id, activePage.id, invented);
    setOcrResult(null);
    setScanStatus('Добавлены реплики для сцены — нажмите «Распознать и озвучить».');
  };

  const handleSpeakSingleBlock = (block: OcrGroupedBlock) => {
    setIsSpeaking(true);
    setActiveTestGender(null);
    setTtsError(null);
    speakBlocks({
      blocks: [block],
      lang: ocrLang,
      voiceMode,
      rate: speechRate,
      voiceProfiles,
      expressiveMode,
      onSynthesizing: (id) => setSynthesizingBlockId(id),
      onDownloadProgress: (info) => setDownloadProgress(info),
      onBlockStart: (id) => setSpeakingBlockId(id),
      onError: (msg) => setTtsError(msg),
      onFinish: () => {
        setIsSpeaking(false);
        setSpeakingBlockId(null);
        setSynthesizingBlockId(null);
        setDownloadProgress(null);
      },
    });
  };

  const handleStopSpeech = () => {
    stopAllSpeech();
    setIsSpeaking(false);
    setActiveTestGender(null);
    setSpeakingBlockId(null);
    setSynthesizingBlockId(null);
    setDownloadProgress(null);
    setScanStatus('Озвучивание остановлено.');
  };

  return (
    <div className="mx-auto max-w-[1440px] px-6 py-6">
      {/* Studio Sub-Toolbar */}
      <div className="mb-6 flex flex-wrap items-center justify-between gap-4 border-b border-[#E5E0D8] pb-4 dark:border-[#23262F]">
        <div>
          <div className="flex flex-wrap items-center gap-2 text-xs text-[#6B655E] dark:text-[#9CA3AF]">
            <span>{activeSeries.originLabel}</span>
            <span aria-hidden="true">·</span>
            <span>{activeSeries.nativeTitle}</span>
            <span aria-hidden="true">·</span>
            <span className="font-mono-tabular">
              Стр. {safePageIdx + 1} / {activeSeries.pages.length}
            </span>
          </div>
          <h1 className="mt-1 font-editorial text-3xl font-semibold tracking-tight text-[#181615] dark:text-[#F2EFE9]">
            {activeSeries.title}
          </h1>
        </div>

        <div className="flex flex-wrap items-center gap-2">
          <div className="flex items-center rounded-lg border border-[#E5E0D8] bg-[#F3EFE8] p-1 dark:border-[#23262F] dark:bg-[#15171E]">
            <button
              type="button"
              onClick={() => setPipelineMode('fixed')}
              className={`rounded-md px-3 py-1.5 text-xs font-medium whitespace-nowrap transition-colors ${
                pipelineMode === 'fixed'
                  ? 'bg-[#FAF8F5] text-[#181615] shadow-xs dark:bg-[#23262F] dark:text-[#F2EFE9]'
                  : 'text-[#6B655E] hover:text-[#181615] dark:text-[#9CA3AF] dark:hover:text-[#F2EFE9]'
              }`}
            >
              Умный ИИ-голос
            </button>
            <button
              type="button"
              onClick={() => setPipelineMode('legacy')}
              className={`rounded-md px-3 py-1.5 text-xs font-medium whitespace-nowrap transition-colors ${
                pipelineMode === 'legacy'
                  ? 'bg-[#FAF8F5] text-[#D9381E] shadow-xs dark:bg-[#23262F] dark:text-[#F87171]'
                  : 'text-[#6B655E] hover:text-[#181615] dark:text-[#9CA3AF] dark:hover:text-[#F2EFE9]'
              }`}
            >
              Режим с багами C++
            </button>
          </div>

          <button
            type="button"
            onClick={onToggleDark}
            aria-label={
              isDark ? 'Переключить на светлую бумагу' : 'Переключить на тёмную тему'
            }
            className="flex h-9 items-center gap-2 rounded-lg border border-[#E5E0D8] bg-[#FAF8F5] px-3 text-xs font-medium text-[#181615] whitespace-nowrap transition-colors hover:bg-[#F3EFE8] dark:border-[#23262F] dark:bg-[#15171E] dark:text-[#F2EFE9] dark:hover:bg-[#1E212B]"
          >
            {isDark ? <Sun className="h-3.5 w-3.5" /> : <Moon className="h-3.5 w-3.5" />}
            <span>{isDark ? 'Бумага' : 'Ночной режим'}</span>
          </button>
        </div>
      </div>

      {/* Main 3-column Studio Grid */}
      <div className="grid grid-cols-1 gap-6 lg:grid-cols-12">
        {/* Left Column: Series Switcher */}
        <aside className="lg:col-span-3">
          <div className="rounded-xl border border-[#E5E0D8] bg-[#F3EFE8]/60 p-4 dark:border-[#23262F] dark:bg-[#15171E]">
            <h2 className="text-xs font-semibold tracking-wide text-[#6B655E] dark:text-[#9CA3AF]">
              Тайтлы в работе
            </h2>

            <div className="mt-3 space-y-2">
              {seriesList.map((item) => {
                const selected = item.id === activeSeries.id;
                return (
                  <button
                    key={item.id}
                    type="button"
                    onClick={() => {
                      onSelectSeries(item.id);
                      onChangePage(0);
                    }}
                    className={`w-full rounded-lg border p-3 text-left transition-colors ${
                      selected
                        ? 'border-[#D9381E] bg-[#FAF8F5] dark:bg-[#1C1F28]'
                        : 'border-transparent bg-transparent hover:border-[#E5E0D8] hover:bg-[#FAF8F5]/70 dark:hover:border-[#23262F] dark:hover:bg-[#1A1D25]'
                    }`}
                  >
                    <div className="text-sm font-semibold text-[#181615] dark:text-[#F2EFE9]">
                      {item.title}
                    </div>
                    <div className="mt-1 flex items-center gap-1.5 text-xs text-[#6B655E] dark:text-[#9CA3AF]">
                      <span>{item.originLabel}</span>
                      <span aria-hidden="true">·</span>
                      <span className="font-mono-tabular">{item.pages.length} стр.</span>
                    </div>
                  </button>
                );
              })}
            </div>

            <div className="mt-5 border-t border-[#E5E0D8] pt-4 dark:border-[#23262F]">
              <h3 className="text-xs font-semibold text-[#6B655E] dark:text-[#9CA3AF]">
                Фильтр предобработки OCR
              </h3>
              <div className="mt-2 grid grid-cols-1 gap-1.5">
                {[
                  { id: 'normal', label: 'Оригинал страницы' },
                  { id: 'adaptive', label: 'Мягкий контраст (новый)' },
                  { id: 'legacy178', label: 'Жёсткий порог gray < 178 (C++)' },
                ].map((opt) => (
                  <button
                    key={opt.id}
                    type="button"
                    onClick={() =>
                      setContrastPreview(opt.id as 'normal' | 'legacy178' | 'adaptive')
                    }
                    className={`rounded-md px-3 py-2 text-left text-xs font-medium transition-colors ${
                      contrastPreview === opt.id
                        ? 'bg-[#181615] text-[#FAF8F5] dark:bg-[#D9381E] dark:text-white'
                        : 'bg-[#FAF8F5] text-[#4A453F] hover:bg-[#E5E0D8]/60 dark:bg-[#1A1D25] dark:text-[#D1D5DB] dark:hover:bg-[#23262F]'
                    }`}
                  >
                    {opt.label}
                  </button>
                ))}
              </div>
              <p className="mt-2.5 text-xs leading-relaxed text-[#6B655E] dark:text-[#9CA3AF]">
                {activeSeries.description}
              </p>
            </div>
          </div>
        </aside>

        {/* Center Column: Comic Canvas Viewport */}
        <section className="lg:col-span-5">
          <div className="overflow-hidden rounded-xl border border-[#E5E0D8] bg-[#F3EFE8]/40 dark:border-[#23262F] dark:bg-[#15171E]">
            <div className="flex items-center justify-between border-b border-[#E5E0D8] px-4 py-2.5 dark:border-[#23262F]">
              <span className="truncate text-xs font-medium text-[#4A453F] dark:text-[#D1D5DB]">
                {activePage?.title || 'Нет выбранной страницы'}
              </span>
              <div className="flex items-center gap-2 shrink-0">
                <button
                  type="button"
                  onClick={() => setShowOverlay((v) => !v)}
                  className="flex items-center gap-1.5 rounded-md px-2 py-1 text-xs font-medium text-[#4A453F] hover:bg-[#E5E0D8]/60 dark:text-[#D1D5DB] dark:hover:bg-[#23262F]"
                >
                  {showOverlay ? (
                    <Eye className="h-3.5 w-3.5" />
                  ) : (
                    <EyeOff className="h-3.5 w-3.5" />
                  )}
                  <span>Рамки OCR</span>
                </button>
                <div className="flex items-center gap-1">
                  <button
                    type="button"
                    disabled={safePageIdx === 0}
                    onClick={() => onChangePage(Math.max(0, safePageIdx - 1))}
                    aria-label="Предыдущая страница"
                    className="flex h-7 w-7 items-center justify-center rounded-md border border-[#E5E0D8] text-[#181615] disabled:opacity-40 dark:border-[#23262F] dark:text-[#F2EFE9]"
                  >
                    <ChevronLeft className="h-4 w-4" />
                  </button>
                  <button
                    type="button"
                    disabled={safePageIdx + 1 >= activeSeries.pages.length}
                    onClick={() =>
                      onChangePage(Math.min(activeSeries.pages.length - 1, safePageIdx + 1))
                    }
                    aria-label="Следующая страница"
                    className="flex h-7 w-7 items-center justify-center rounded-md border border-[#E5E0D8] text-[#181615] disabled:opacity-40 dark:border-[#23262F] dark:text-[#F2EFE9]"
                  >
                    <ChevronRight className="h-4 w-4" />
                  </button>
                </div>
              </div>
            </div>

            <div className="relative flex justify-center bg-[#EBE6DC] p-4 dark:bg-[#090A0D]">
              {canvasError ? (
                <div className="flex h-96 items-center justify-center text-sm text-[#D9381E]">
                  {canvasError}
                </div>
              ) : (
                <div className="relative inline-block max-w-full overflow-hidden rounded-lg shadow-sm">
                  <canvas
                    ref={displayCanvasRef}
                    className="block h-auto max-h-[680px] w-auto max-w-full"
                  />

                  {showOverlay && ocrResult && ocrResult.lines.length > 0 && (
                    <svg
                      viewBox={`0 0 ${canvasDims.width} ${canvasDims.height}`}
                      className="pointer-events-none absolute inset-0 h-full w-full"
                      preserveAspectRatio="none"
                    >
                      {ocrResult.lines.map((line) => {
                        const isActiveBubble = speakingBlockId === line.bubbleGroup;
                        return (
                          <g key={line.id}>
                            <rect
                              x={line.bbox.x0}
                              y={line.bbox.y0}
                              width={Math.max(10, line.bbox.x1 - line.bbox.x0)}
                              height={Math.max(10, line.bbox.y1 - line.bbox.y0)}
                              fill={
                                isActiveBubble
                                  ? 'rgba(217, 56, 30, 0.16)'
                                  : 'rgba(24, 22, 21, 0.06)'
                              }
                              stroke={isActiveBubble ? '#D9381E' : '#2563EB'}
                              strokeWidth={Math.max(2, canvasDims.width * 0.0025)}
                              rx={4}
                            />
                            <rect
                              x={line.bbox.x0}
                              y={Math.max(0, line.bbox.y0 - 22)}
                              width={26}
                              height={20}
                              rx={4}
                              fill={isActiveBubble ? '#D9381E' : '#2563EB'}
                            />
                            <text
                              x={line.bbox.x0 + 13}
                              y={Math.max(0, line.bbox.y0 - 22) + 14}
                              textAnchor="middle"
                              fill="#FFFFFF"
                              fontSize="12"
                              fontWeight="700"
                              fontFamily="JetBrains Mono, monospace"
                            >
                              {line.order}
                            </text>
                          </g>
                        );
                      })}
                    </svg>
                  )}
                </div>
              )}
            </div>
          </div>
        </section>

        {/* Right Column: OCR & Voice Controls + Extracted Bubbles */}
        <aside className="lg:col-span-4">
          <div className="rounded-xl border border-[#E5E0D8] bg-[#FAF8F5] p-5 dark:border-[#23262F] dark:bg-[#15171E]">
            <h2 className="text-base font-semibold text-[#181615] dark:text-[#F2EFE9]">
              Распознавание и живая озвучка
            </h2>
            <p className="mt-1 text-xs text-[#6B655E] dark:text-[#9CA3AF]">
              ИИ определяет пол персонажа, авторский текст и интонацию по фразам и знакам.
            </p>

            <div className="mt-4 space-y-3">
              <div>
                <label
                  htmlFor="ocr-lang"
                  className="block text-xs font-medium text-[#4A453F] dark:text-[#D1D5DB]"
                >
                  Язык текста на странице
                </label>
                <select
                  id="ocr-lang"
                  value={ocrLang}
                  onChange={(e) => setOcrLang(e.target.value as OcrLanguage)}
                  className="mt-1 w-full rounded-lg border border-[#E5E0D8] bg-[#F3EFE8]/60 px-3 py-2 text-sm text-[#181615] focus-visible:outline-2 focus-visible:outline-[#D9381E] dark:border-[#23262F] dark:bg-[#0D0E12] dark:text-[#F2EFE9]"
                >
                  {LANG_OPTIONS.map((opt) => (
                    <option key={opt.value} value={opt.value}>
                      {opt.label}
                    </option>
                  ))}
                </select>
              </div>

              <div>
                <label
                  htmlFor="reading-dir"
                  className="block text-xs font-medium text-[#4A453F] dark:text-[#D1D5DB]"
                >
                  Порядок чтения панелей
                </label>
                <select
                  id="reading-dir"
                  value={direction}
                  onChange={(e) => setDirection(e.target.value as ReadingDirection)}
                  className="mt-1 w-full rounded-lg border border-[#E5E0D8] bg-[#F3EFE8]/60 px-3 py-2 text-sm text-[#181615] focus-visible:outline-2 focus-visible:outline-[#D9381E] dark:border-[#23262F] dark:bg-[#0D0E12] dark:text-[#F2EFE9]"
                >
                  {DIRECTION_OPTIONS.map((opt) => (
                    <option key={opt.value} value={opt.value}>
                      {opt.label}
                    </option>
                  ))}
                </select>
              </div>

              <div className="grid grid-cols-2 gap-3">
                <div>
                  <label
                    htmlFor="voice-mode"
                    className="block text-xs font-medium text-[#4A453F] dark:text-[#D1D5DB]"
                  >
                    Голос диктора
                  </label>
                  <select
                    id="voice-mode"
                    value={voiceMode}
                    onChange={(e) => setVoiceMode(e.target.value as VoiceMode)}
                    className="mt-1 w-full rounded-lg border border-[#E5E0D8] bg-[#F3EFE8]/60 px-3 py-2 text-sm text-[#181615] focus-visible:outline-2 focus-visible:outline-[#D9381E] dark:border-[#23262F] dark:bg-[#0D0E12] dark:text-[#F2EFE9]"
                  >
                    <option value="auto">Авто (Ж / М / Старец)</option>
                    <option value="female">Только женский</option>
                    <option value="male">Только мужской</option>
                  </select>
                </div>

                <div>
                  <label
                    htmlFor="speech-rate"
                    className="block text-xs font-medium text-[#4A453F] dark:text-[#D1D5DB]"
                  >
                    Темп речи ({speechRate.toFixed(1)}×)
                  </label>
                  <input
                    id="speech-rate"
                    type="range"
                    min="0.7"
                    max="1.5"
                    step="0.1"
                    value={speechRate}
                    onChange={(e) => setSpeechRate(parseFloat(e.target.value))}
                    className="mt-3 w-full accent-[#D9381E]"
                  />
                </div>
              </div>

              {/* Expressive Prosody Toggle + Voice Test */}
              <div className="space-y-2 rounded-lg border border-[#E5E0D8] bg-[#F3EFE8]/50 px-3 py-2.5 dark:border-[#23262F] dark:bg-[#0D0E12]">
                <div className="flex items-center justify-between gap-2">
                  <label className="flex cursor-pointer items-center gap-2 text-xs text-[#181615] dark:text-[#F2EFE9]">
                    <input
                      type="checkbox"
                      checked={expressiveMode}
                      onChange={(e) => setExpressiveMode(e.target.checked)}
                      className="accent-[#D9381E]"
                    />
                    <span>Живая интонация и паузы</span>
                  </label>

                  <button
                    type="button"
                    onClick={handleTestVoicePair}
                    className="text-xs font-semibold text-[#D9381E] whitespace-nowrap hover:underline"
                  >
                    Тест Ж / М / Старец
                  </button>
                </div>

                <div className="space-y-2 border-t border-[#E5E0D8]/70 pt-2 dark:border-[#23262F]">
                  <label className="flex cursor-pointer items-center gap-2 text-xs text-[#4A453F] dark:text-[#D1D5DB]">
                    <input
                      type="checkbox"
                      checked={lowRamMode}
                      onChange={(e) => {
                        setLowRamMode(e.target.checked);
                        setLowMemoryMode(e.target.checked);
                      }}
                      className="accent-[#D9381E]"
                    />
                    <span>Экономный режим ОЗУ (для слабых ПК)</span>
                  </label>
                </div>
              </div>

              {/* Active Voice Profile Summary + Jump to 3-Voice Tuning Panels */}
              <div className="flex items-center justify-between gap-2 text-[11px] leading-snug text-[#6B655E] dark:text-[#9CA3AF]">
                <div className="min-w-0 truncate">
                  Ж: {voiceProfiles.female.pitch.toFixed(2)}× · М:{' '}
                  {voiceProfiles.male.pitch.toFixed(2)}× · Старец:{' '}
                  {voiceProfiles.neutral.pitch.toFixed(2)}×
                </div>
                <a
                  href="#voice-tuning-studio"
                  className="font-semibold text-[#D9381E] whitespace-nowrap hover:underline"
                >
                  Настроить 3 голоса ↓
                </a>
              </div>
            </div>

            {/* Primary Actions */}
            <div className="mt-4 flex items-center gap-2">
              <button
                type="button"
                disabled={isScanning}
                onClick={() => handleRunOcrAndSpeak(true)}
                className="flex flex-1 items-center justify-center gap-2 rounded-lg bg-[#D9381E] px-4 py-2.5 text-sm font-semibold text-white transition-colors hover:bg-[#B82D17] disabled:opacity-60"
              >
                <Volume2 className="h-4 w-4" />
                <span>{isScanning ? 'Сканирование...' : 'Распознать и озвучить'}</span>
              </button>

              <button
                type="button"
                disabled={isScanning}
                onClick={() => handleRunOcrAndSpeak(false)}
                title="Только распознать текст без озвучки"
                className="flex items-center justify-center rounded-lg border border-[#E5E0D8] bg-[#F3EFE8] px-3 py-2.5 text-sm font-medium text-[#181615] hover:bg-[#E5E0D8] dark:border-[#23262F] dark:bg-[#1E212B] dark:text-[#F2EFE9] dark:hover:bg-[#2A2E3B]"
              >
                <ScanText className="h-4 w-4" />
              </button>

              {isSpeaking && (
                <button
                  type="button"
                  onClick={handleStopSpeech}
                  title="Остановить озвучивание"
                  className="flex items-center justify-center rounded-lg border border-[#D9381E]/40 bg-[#D9381E]/10 px-3 py-2.5 text-sm font-medium text-[#D9381E] hover:bg-[#D9381E]/20"
                >
                  {speakingBlockId ? (
                    <Square className="h-4 w-4" />
                  ) : (
                    <Pause className="h-4 w-4" />
                  )}
                </button>
              )}
            </div>

            <button
              type="button"
              onClick={handleInventDialogue}
              className="mt-2.5 flex w-full items-center justify-center gap-2 rounded-lg border border-[#E5E0D8] bg-[#F3EFE8]/60 px-3 py-2 text-xs font-medium text-[#181615] transition-colors hover:bg-[#E5E0D8] dark:border-[#23262F] dark:bg-[#0D0E12] dark:text-[#F2EFE9] dark:hover:bg-[#1E212B]"
            >
              <Sparkles className="h-3.5 w-3.5 text-[#D9381E]" />
              <span>Придумать новые реплики для сцены</span>
            </button>

            {/* Progress & Status */}
            <div className="mt-4">
              {(isScanning || downloadProgress) && (
                <div className="mb-2 h-1.5 w-full overflow-hidden rounded-full bg-[#E5E0D8] dark:bg-[#23262F]">
                  <div
                    className="h-full bg-[#D9381E] transition-all duration-150"
                    style={{
                      width: `${
                        downloadProgress
                          ? downloadProgress.percent
                          : Math.round(scanProgress * 100)
                      }%`,
                    }}
                  />
                </div>
              )}
              <div className="font-mono-tabular text-xs text-[#6B655E] dark:text-[#9CA3AF]">
                {downloadProgress
                  ? `Кэширование модели ${downloadProgress.voiceId}: ${downloadProgress.loadedMb}/${downloadProgress.totalMb} МБ (${downloadProgress.percent}%)`
                  : synthesizingBlockId !== null
                    ? 'Локальный нейросетевой синтез (Silero / Piper)...'
                    : scanStatus}
              </div>
            </div>

            {ttsError && (
              <div className="mt-3 rounded-lg border border-[#D9381E]/40 bg-[#D9381E]/10 p-3 text-xs text-[#D9381E]">
                {ttsError}
              </div>
            )}

            {ocrResult?.warnings && ocrResult.warnings.length > 0 && (
              <div className="mt-3 rounded-lg border border-[#D97706]/40 bg-[#D97706]/10 p-3 text-xs text-[#92400E] dark:text-[#FCD34D]">
                {ocrResult.warnings.map((w, i) => (
                  <p key={i}>{w}</p>
                ))}
              </div>
            )}

            {/* Extracted Speech Bubbles List */}
            <div className="mt-5 border-t border-[#E5E0D8] pt-4 dark:border-[#23262F]">
              <div className="flex items-center justify-between">
                <h3 className="text-xs font-semibold text-[#6B655E] dark:text-[#9CA3AF]">
                  Очередь реплик ({ocrResult?.groupedBlocks.length ?? 0})
                </h3>
                {ocrResult && (
                  <span className="font-mono-tabular text-xs text-[#6B655E] dark:text-[#9CA3AF]">
                    {ocrResult.modeUsed === 'fixed' ? 'ИИ-классификация' : 'Наследие C++'}
                  </span>
                )}
              </div>

              {!ocrResult ? (
                <p className="mt-3 text-xs leading-relaxed text-[#6B655E] dark:text-[#9CA3AF]">
                  Нажмите «Распознать и озвучить», чтобы услышать разницу мужского и
                  женского тембра, паузы и интонации.
                </p>
              ) : ocrResult.groupedBlocks.length === 0 ? (
                <div className="mt-3 space-y-2.5">
                  <p className="text-xs text-[#6B655E] dark:text-[#9CA3AF]">
                    На этой странице нет распознанного текста (пустые поля пропущены). Вы
                    можете добавить реплики для сцены кнопкой выше.
                  </p>
                </div>
              ) : (
                <div className="mt-3 max-h-[340px] space-y-2.5 overflow-y-auto pr-1">
                  {ocrResult.groupedBlocks.map((block) => {
                    const active = speakingBlockId === block.id;
                    const genderLabel =
                      block.gender === 'female'
                        ? 'Женский'
                        : block.gender === 'male'
                          ? 'Мужской'
                          : 'Старец (рассказчик)';

                    return (
                      <div
                        key={block.id}
                        className={`rounded-lg border p-3 transition-colors ${
                          active
                            ? 'border-[#D9381E] bg-[#D9381E]/5'
                            : 'border-[#E5E0D8] bg-[#F3EFE8]/40 dark:border-[#23262F] dark:bg-[#0D0E12]'
                        }`}
                      >
                        <div className="flex items-center justify-between gap-2">
                          <div className="flex flex-wrap items-center gap-1.5 text-xs text-[#6B655E] dark:text-[#9CA3AF]">
                            <span className="font-mono-tabular font-semibold text-[#181615] dark:text-[#F2EFE9]">
                              #{block.id}
                            </span>
                            <span aria-hidden="true">·</span>
                            <span className="font-medium text-[#181615] dark:text-[#F2EFE9]">
                              {genderLabel}
                            </span>
                            <span aria-hidden="true">·</span>
                            <span>{EMOTION_LABELS[block.emotion]}</span>
                          </div>

                          <button
                            type="button"
                            onClick={() => handleSpeakSingleBlock(block)}
                            aria-label={`Озвучить реплику ${block.id}`}
                            className="flex h-7 items-center gap-1 rounded px-2 text-xs font-medium text-[#D9381E] shrink-0 hover:bg-[#D9381E]/10"
                          >
                            <Play className="h-3 w-3" />
                            <span>Озвучить</span>
                          </button>
                        </div>

                        <p className="mt-1.5 text-sm leading-relaxed text-[#181615] dark:text-[#F2EFE9]">
                          {block.text}
                        </p>

                        <div className="mt-2 flex items-center justify-between gap-2 border-t border-[#E5E0D8]/70 pt-2 text-[11px] text-[#6B655E] dark:border-[#23262F] dark:text-[#9CA3AF]">
                          <span className="truncate">{block.genderReason}</span>
                          <div className="flex items-center gap-1 shrink-0">
                            {(
                              [
                                { g: 'female', label: 'Ж' },
                                { g: 'male', label: 'М' },
                                { g: 'neutral', label: 'Д' },
                              ] as const
                            ).map((opt) => (
                              <button
                                key={opt.g}
                                type="button"
                                onClick={() => handleOverrideBlockGender(block.id, opt.g)}
                                title={`Переключить голос на: ${opt.label}`}
                                className={`h-5 w-5 rounded text-[10px] font-semibold transition-colors ${
                                  block.gender === opt.g
                                    ? 'bg-[#181615] text-white dark:bg-[#D9381E]'
                                    : 'bg-[#E5E0D8]/60 text-[#4A453F] hover:bg-[#E5E0D8] dark:bg-[#1E212B] dark:text-[#D1D5DB]'
                                }`}
                              >
                                {opt.label}
                              </button>
                            ))}
                          </div>
                        </div>
                      </div>
                    );
                  })}
                </div>
              )}
            </div>
          </div>
        </aside>
      </div>

      {/* Independent 3-Voice Tuning Studio */}
      <VoiceTuningPanels
        profiles={voiceProfiles}
        activeTestGender={activeTestGender}
        onUpdateProfile={handleUpdateVoiceProfile}
        onResetProfile={handleResetVoiceProfile}
        onResetAll={handleResetAllVoiceProfiles}
        onTestRole={handleTestSingleRole}
        onTestAllThree={handleTestVoicePair}
        onStopSpeech={handleStopSpeech}
      />
    </div>
  );
};
