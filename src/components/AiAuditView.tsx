import React, { useState } from 'react';
import { AlertTriangle, CheckCircle2 } from 'lucide-react';
import { AI_AUDIT_FINDINGS } from '../data/aiAuditFindings';
import type { AiAuditFinding } from '../types/manga';

const CATEGORIES: ('Все' | AiAuditFinding['category'])[] = [
  'Все',
  'OCR и языки',
  'Порядок чтения',
  'Piper TTS',
  'Потоки и UI',
];

export const AiAuditView: React.FC = () => {
  const [selectedCategory, setSelectedCategory] = useState<
    'Все' | AiAuditFinding['category']
  >('Все');

  const visibleFindings =
    selectedCategory === 'Все'
      ? AI_AUDIT_FINDINGS
      : AI_AUDIT_FINDINGS.filter((f) => f.category === selectedCategory);

  return (
    <div className="mx-auto max-w-[1200px] px-6 py-8">
      <div className="border-b border-[#E5E0D8] pb-6 dark:border-[#23262F]">
        <div className="text-xs font-medium text-[#6B655E] dark:text-[#9CA3AF]">
          Инженерный разбор исходного кода · src/main.cpp · resources/tts/piper_worker.py
        </div>
        <h1 className="mt-2 font-editorial text-4xl font-semibold tracking-tight text-[#181615] dark:text-[#F2EFE9] text-balance">
          Ошибки встроенного ИИ и пайплайна озвучивания
        </h1>
        <p className="mt-3 max-w-3xl text-sm leading-relaxed text-[#4A453F] dark:text-[#D1D5DB]">
          В исходном прототипе задействованы два ИИ-компонента: движок распознавания{' '}
          <span className="font-mono-tabular text-xs">Windows.Media.Ocr</span> и нейросетевой
          офлайн-синтезатор <span className="font-mono-tabular text-xs">Piper TTS (ONNX)</span>.
          Ниже собраны 7 конкретных дефектов в коде, которые мешают корректно читать
          корейскую манхву, китайскую маньхуа и японскую мангу.
        </p>

        {/* Segmented Filter */}
        <div className="mt-6 flex flex-wrap items-center gap-1.5 rounded-lg border border-[#E5E0D8] bg-[#F3EFE8] p-1 w-fit dark:border-[#23262F] dark:bg-[#15171E]">
          {CATEGORIES.map((cat) => {
            const active = selectedCategory === cat;
            return (
              <button
                key={cat}
                type="button"
                onClick={() => setSelectedCategory(cat)}
                className={`rounded-md px-3 py-1.5 text-xs font-medium whitespace-nowrap transition-colors ${
                  active
                    ? 'bg-[#FAF8F5] text-[#181615] shadow-xs dark:bg-[#23262F] dark:text-[#F2EFE9]'
                    : 'text-[#6B655E] hover:text-[#181615] dark:text-[#9CA3AF] dark:hover:text-[#F2EFE9]'
                }`}
              >
                {cat}
              </button>
            );
          })}
        </div>
      </div>

      {/* Summary Metrics Strip */}
      <div className="grid grid-cols-2 gap-4 border-b border-[#E5E0D8] py-5 sm:grid-cols-4 dark:border-[#23262F]">
        <div>
          <div className="text-xs text-[#6B655E] dark:text-[#9CA3AF]">Найдено дефектов</div>
          <div className="mt-1 font-mono-tabular text-2xl font-semibold text-[#181615] dark:text-[#F2EFE9]">
            7
          </div>
        </div>
        <div>
          <div className="text-xs text-[#6B655E] dark:text-[#9CA3AF]">Критических</div>
          <div className="mt-1 font-mono-tabular text-2xl font-semibold text-[#D9381E]">
            3
          </div>
        </div>
        <div>
          <div className="text-xs text-[#6B655E] dark:text-[#9CA3AF]">Языков в исходнике</div>
          <div className="mt-1 font-mono-tabular text-2xl font-semibold text-[#181615] dark:text-[#F2EFE9]">
            1 (ru-RU)
          </div>
        </div>
        <div>
          <div className="text-xs text-[#6B655E] dark:text-[#9CA3AF]">После исправления</div>
          <div className="mt-1 font-mono-tabular text-2xl font-semibold text-[#16A34A]">
            5 (RU/KO/JA/ZH/EN)
          </div>
        </div>
      </div>

      {/* Findings List */}
      <div className="mt-8 space-y-8">
        {visibleFindings.map((finding) => (
          <article
            key={finding.id}
            className="rounded-xl border border-[#E5E0D8] bg-[#FAF8F5] p-6 dark:border-[#23262F] dark:bg-[#15171E]"
          >
            <div className="flex flex-wrap items-center justify-between gap-2 text-xs text-[#6B655E] dark:text-[#9CA3AF]">
              <div className="flex flex-wrap items-center gap-2">
                <span className="font-mono-tabular font-semibold text-[#181615] dark:text-[#F2EFE9]">
                  {finding.number}.
                </span>
                <span>{finding.category}</span>
                <span aria-hidden="true">·</span>
                <span className="font-mono-tabular">{finding.location}</span>
              </div>
              <div className="flex items-center gap-1.5 font-medium text-[#D9381E]">
                <AlertTriangle className="h-3.5 w-3.5" />
                <span>{finding.severity}</span>
              </div>
            </div>

            <h2 className="mt-2.5 text-xl font-semibold tracking-tight text-[#181615] dark:text-[#F2EFE9]">
              {finding.title}
            </h2>

            <p className="mt-2.5 text-sm leading-relaxed text-[#4A453F] dark:text-[#D1D5DB]">
              {finding.summary}
            </p>

            <div className="mt-3 rounded-lg bg-[#F3EFE8]/70 px-4 py-2.5 text-xs leading-relaxed text-[#181615] dark:bg-[#0D0E12] dark:text-[#E5E7EB]">
              <span className="font-semibold">Влияние на комиксы: </span>
              {finding.impactOnComics}
            </div>

            <div className="mt-5 grid grid-cols-1 gap-4 lg:grid-cols-2">
              <div className="overflow-hidden rounded-lg border border-[#E5E0D8] dark:border-[#23262F]">
                <div className="flex items-center justify-between border-b border-[#E5E0D8] bg-[#F3EFE8] px-3.5 py-2 text-xs font-medium text-[#D9381E] dark:border-[#23262F] dark:bg-[#1A1D25]">
                  <span>Проблемный фрагмент в оригинале</span>
                </div>
                <pre className="overflow-x-auto bg-[#FAF8F5] p-3.5 font-mono-tabular text-xs leading-relaxed text-[#181615] dark:bg-[#0D0E12] dark:text-[#E5E7EB]">
                  <code>{finding.brokenCode}</code>
                </pre>
              </div>

              <div className="overflow-hidden rounded-lg border border-[#E5E0D8] dark:border-[#23262F]">
                <div className="flex items-center gap-1.5 border-b border-[#E5E0D8] bg-[#F3EFE8] px-3.5 py-2 text-xs font-medium text-[#16A34A] dark:border-[#23262F] dark:bg-[#1A1D25]">
                  <CheckCircle2 className="h-3.5 w-3.5" />
                  <span>Архитектурное решение</span>
                </div>
                <pre className="overflow-x-auto bg-[#FAF8F5] p-3.5 font-mono-tabular text-xs leading-relaxed text-[#181615] dark:bg-[#0D0E12] dark:text-[#E5E7EB]">
                  <code>{finding.fixedCode}</code>
                </pre>
              </div>
            </div>
          </article>
        ))}
      </div>
    </div>
  );
};
