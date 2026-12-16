import React, { useState } from 'react';
import { Play, RotateCcw, SlidersHorizontal, Square } from 'lucide-react';
import type { SpeakerGender } from '../utils/voiceAi';
import {
  DEFAULT_VOICE_PROFILES,
  VOICE_ROLE_META,
  VOICE_SOURCE_OPTIONS,
  type VoiceProfilesMap,
  type VoiceRoleProfile,
  type VoiceSourceId,
} from '../utils/voiceProfiles';

interface VoiceTuningPanelsProps {
  profiles: VoiceProfilesMap;
  activeTestGender: SpeakerGender | null;
  onUpdateProfile: (gender: SpeakerGender, next: VoiceRoleProfile) => void;
  onResetProfile: (gender: SpeakerGender) => void;
  onResetAll: () => void;
  onTestRole: (gender: SpeakerGender, customText: string) => void;
  onTestAllThree: () => void;
  onStopSpeech: () => void;
}

export const VoiceTuningPanels: React.FC<VoiceTuningPanelsProps> = ({
  profiles,
  activeTestGender,
  onUpdateProfile,
  onResetProfile,
  onResetAll,
  onTestRole,
  onTestAllThree,
  onStopSpeech,
}) => {
  const [sampleTexts, setSampleTexts] = useState<Record<SpeakerGender, string>>(() => ({
    female: VOICE_ROLE_META[0].sampleText,
    male: VOICE_ROLE_META[1].sampleText,
    neutral: VOICE_ROLE_META[2].sampleText,
  }));

  const updateField = <K extends keyof VoiceRoleProfile>(
    gender: SpeakerGender,
    field: K,
    value: VoiceRoleProfile[K]
  ) => {
    onUpdateProfile(gender, {
      ...profiles[gender],
      [field]: value,
    });
  };

  return (
    <section
      id="voice-tuning-studio"
      className="mt-6 rounded-xl border border-[#E5E0D8] bg-[#FAF8F5] p-5 dark:border-[#23262F] dark:bg-[#15171E]"
    >
      <div className="mb-4 flex flex-wrap items-center justify-between gap-3 border-b border-[#E5E0D8] pb-4 dark:border-[#23262F]">
        <div className="flex items-start gap-2.5">
          <SlidersHorizontal className="mt-0.5 h-4 w-4 shrink-0 text-[#D9381E]" />
          <div>
            <h2 className="text-base font-semibold text-[#181615] dark:text-[#F2EFE9]">
              Студия настройки трёх голосов (100% офлайн)
            </h2>
            <p className="mt-0.5 text-xs text-[#6B655E] dark:text-[#9CA3AF]">
              Женский голос работает на нейросети Silero v5 (Ксения), мужской и рассказчик —
              на локальном Piper VITS. Все настройки сохраняются автоматически.
            </p>
          </div>
        </div>

        <div className="flex flex-wrap items-center gap-2 shrink-0">
          <button
            type="button"
            onClick={onTestAllThree}
            className="flex h-8 items-center gap-1.5 rounded-lg bg-[#D9381E] px-3 text-xs font-semibold text-white whitespace-nowrap transition-colors hover:bg-[#B82D17]"
          >
            <Play className="h-3.5 w-3.5" />
            <span>Тест всех трёх</span>
          </button>

          <button
            type="button"
            onClick={onResetAll}
            className="flex h-8 items-center gap-1.5 rounded-lg border border-[#E5E0D8] bg-[#F3EFE8] px-3 text-xs font-medium text-[#181615] whitespace-nowrap transition-colors hover:bg-[#E5E0D8] dark:border-[#23262F] dark:bg-[#1E212B] dark:text-[#F2EFE9] dark:hover:bg-[#2A2E3B]"
          >
            <RotateCcw className="h-3.5 w-3.5" />
            <span>Сбросить все</span>
          </button>
        </div>
      </div>

      <div className="grid grid-cols-1 gap-4 lg:grid-cols-3">
        {VOICE_ROLE_META.map((meta) => {
          const profile = profiles[meta.gender] || DEFAULT_VOICE_PROFILES[meta.gender];
          const isPlayingThis = activeTestGender === meta.gender;

          return (
            <div
              key={meta.gender}
              className="flex flex-col justify-between rounded-xl border border-[#E5E0D8] bg-[#F3EFE8]/45 p-4 dark:border-[#23262F] dark:bg-[#0D0E12]"
            >
              <div>
                <div className="flex items-start justify-between gap-2">
                  <div>
                    <h3 className="text-sm font-semibold text-[#181615] dark:text-[#F2EFE9]">
                      {meta.title}
                    </h3>
                    <p className="mt-0.5 text-[11px] text-[#6B655E] dark:text-[#9CA3AF]">
                      {meta.subtitle}
                    </p>
                  </div>

                  <button
                    type="button"
                    onClick={() => onResetProfile(meta.gender)}
                    title="Сбросить настройки этого голоса"
                    className="flex h-7 items-center gap-1 rounded-md border border-[#E5E0D8] bg-[#FAF8F5] px-2 text-[11px] font-medium text-[#4A453F] shrink-0 hover:bg-[#E5E0D8] dark:border-[#23262F] dark:bg-[#15171E] dark:text-[#D1D5DB] dark:hover:bg-[#23262F]"
                  >
                    <RotateCcw className="h-3 w-3" />
                    <span>Сброс</span>
                  </button>
                </div>

                {/* Source selector */}
                <div className="mt-3 space-y-2.5">
                  <div>
                    <label
                      htmlFor={`voice-src-${meta.gender}`}
                      className="block text-[11px] font-medium text-[#4A453F] dark:text-[#D1D5DB]"
                    >
                      Нейросетевая модель
                    </label>
                    <select
                      id={`voice-src-${meta.gender}`}
                      value={profile.source}
                      onChange={(e) =>
                        updateField(meta.gender, 'source', e.target.value as VoiceSourceId)
                      }
                      className="mt-1 w-full rounded-lg border border-[#E5E0D8] bg-[#FAF8F5] px-2.5 py-1.5 text-xs text-[#181615] focus-visible:outline-2 focus-visible:outline-[#D9381E] dark:border-[#23262F] dark:bg-[#15171E] dark:text-[#F2EFE9]"
                    >
                      {VOICE_SOURCE_OPTIONS.map((opt) => (
                        <option key={opt.value} value={opt.value}>
                          {opt.label}
                        </option>
                      ))}
                    </select>
                  </div>

                  {/* Core Pitch & Speed */}
                  <div className="grid grid-cols-2 gap-3 pt-1">
                    <div>
                      <div className="flex items-center justify-between text-[11px] text-[#4A453F] dark:text-[#D1D5DB]">
                        <span>Высота тона</span>
                        <span className="font-mono-tabular font-semibold">
                          {profile.pitch.toFixed(2)}×
                        </span>
                      </div>
                      <input
                        aria-label={`${meta.title}: высота тона`}
                        type="range"
                        min="0.78"
                        max="1.24"
                        step="0.01"
                        value={profile.pitch}
                        onChange={(e) =>
                          updateField(meta.gender, 'pitch', parseFloat(e.target.value))
                        }
                        className="mt-1 w-full accent-[#D9381E]"
                      />
                    </div>

                    <div>
                      <div className="flex items-center justify-between text-[11px] text-[#4A453F] dark:text-[#D1D5DB]">
                        <span>Скорость</span>
                        <span className="font-mono-tabular font-semibold">
                          {profile.speed.toFixed(2)}×
                        </span>
                      </div>
                      <input
                        aria-label={`${meta.title}: скорость речи`}
                        type="range"
                        min="0.70"
                        max="1.40"
                        step="0.02"
                        value={profile.speed}
                        onChange={(e) =>
                          updateField(meta.gender, 'speed', parseFloat(e.target.value))
                        }
                        className="mt-1 w-full accent-[#D9381E]"
                      />
                    </div>
                  </div>

                  {/* Timbre & Acoustic Controls */}
                  <div className="grid grid-cols-2 gap-3">
                    <div>
                      <div className="flex items-center justify-between text-[11px] text-[#4A453F] dark:text-[#D1D5DB]">
                        <span>Глубина (бас)</span>
                        <span className="font-mono-tabular font-semibold">
                          {profile.bassDb > 0 ? `+${profile.bassDb.toFixed(1)}` : profile.bassDb.toFixed(1)} дБ
                        </span>
                      </div>
                      <input
                        aria-label={`${meta.title}: глубина баса`}
                        type="range"
                        min="-6"
                        max="8"
                        step="0.5"
                        value={profile.bassDb}
                        onChange={(e) =>
                          updateField(meta.gender, 'bassDb', parseFloat(e.target.value))
                        }
                        className="mt-1 w-full accent-[#D9381E]"
                      />
                    </div>

                    <div>
                      <div className="flex items-center justify-between text-[11px] text-[#4A453F] dark:text-[#D1D5DB]">
                        <span>Мягкость / верх</span>
                        <span className="font-mono-tabular font-semibold">
                          {profile.airDb > 0 ? `+${profile.airDb.toFixed(1)}` : profile.airDb.toFixed(1)} дБ
                        </span>
                      </div>
                      <input
                        aria-label={`${meta.title}: мягкость верха`}
                        type="range"
                        min="-6"
                        max="6"
                        step="0.5"
                        value={profile.airDb}
                        onChange={(e) =>
                          updateField(meta.gender, 'airDb', parseFloat(e.target.value))
                        }
                        className="mt-1 w-full accent-[#D9381E]"
                      />
                    </div>
                  </div>

                  <div className="grid grid-cols-2 gap-3">
                    <div>
                      <div className="flex items-center justify-between text-[11px] text-[#4A453F] dark:text-[#D1D5DB]">
                        <span>Живость</span>
                        <span className="font-mono-tabular font-semibold">
                          {Math.round(profile.expressiveness * 100)}%
                        </span>
                      </div>
                      <input
                        aria-label={`${meta.title}: живость интонации`}
                        type="range"
                        min="0.50"
                        max="0.88"
                        step="0.02"
                        value={profile.expressiveness}
                        onChange={(e) =>
                          updateField(
                            meta.gender,
                            'expressiveness',
                            parseFloat(e.target.value)
                          )
                        }
                        className="mt-1 w-full accent-[#D9381E]"
                      />
                    </div>

                    <div>
                      <div className="flex items-center justify-between text-[11px] text-[#4A453F] dark:text-[#D1D5DB]">
                        <span>Акустика</span>
                        <span className="font-mono-tabular font-semibold">
                          {profile.roomMixPct}%
                        </span>
                      </div>
                      <input
                        aria-label={`${meta.title}: акустика комнаты`}
                        type="range"
                        min="0"
                        max="20"
                        step="1"
                        value={profile.roomMixPct}
                        onChange={(e) =>
                          updateField(
                            meta.gender,
                            'roomMixPct',
                            parseInt(e.target.value, 10)
                          )
                        }
                        className="mt-1 w-full accent-[#D9381E]"
                      />
                    </div>
                  </div>

                  {/* Pause Control */}
                  <div>
                    <div className="flex items-center justify-between text-[11px] text-[#4A453F] dark:text-[#D1D5DB]">
                      <span>Паузы между фразами</span>
                      <span className="font-mono-tabular font-semibold">
                        {profile.pauseMs} мс
                      </span>
                    </div>
                    <input
                      aria-label={`${meta.title}: паузы между фразами`}
                      type="range"
                      min="80"
                      max="500"
                      step="10"
                      value={profile.pauseMs}
                      onChange={(e) =>
                        updateField(meta.gender, 'pauseMs', parseInt(e.target.value, 10))
                      }
                      className="mt-1 w-full accent-[#D9381E]"
                    />
                  </div>
                </div>
              </div>

              {/* Editable Test Phrase & Play Button */}
              <div className="mt-3 border-t border-[#E5E0D8] pt-3 dark:border-[#23262F]">
                <input
                  type="text"
                  aria-label={`Пробный текст: ${meta.title}`}
                  value={sampleTexts[meta.gender]}
                  onChange={(e) =>
                    setSampleTexts((prev) => ({
                      ...prev,
                      [meta.gender]: e.target.value,
                    }))
                  }
                  placeholder="Введите любую фразу для проверки голоса..."
                  className="w-full rounded-lg border border-[#E5E0D8] bg-[#FAF8F5] px-2.5 py-1.5 text-xs text-[#181615] placeholder:text-[#9CA3AF] focus-visible:outline-2 focus-visible:outline-[#D9381E] dark:border-[#23262F] dark:bg-[#15171E] dark:text-[#F2EFE9]"
                />

                <button
                  type="button"
                  onClick={() =>
                    isPlayingThis
                      ? onStopSpeech()
                      : onTestRole(
                          meta.gender,
                          sampleTexts[meta.gender].trim() || meta.sampleText
                        )
                  }
                  className={`mt-2 flex w-full items-center justify-center gap-1.5 rounded-lg px-3 py-2 text-xs font-semibold transition-colors ${
                    isPlayingThis
                      ? 'bg-[#181615] text-white dark:bg-[#23262F]'
                      : 'border border-[#D9381E]/40 bg-[#D9381E]/10 text-[#D9381E] hover:bg-[#D9381E]/20'
                  }`}
                >
                  {isPlayingThis ? (
                    <>
                      <Square className="h-3.5 w-3.5" />
                      <span>Остановить пробу</span>
                    </>
                  ) : (
                    <>
                      <Play className="h-3.5 w-3.5" />
                      <span>Синтезировать и прослушать</span>
                    </>
                  )}
                </button>
              </div>
            </div>
          );
        })}
      </div>
    </section>
  );
};
