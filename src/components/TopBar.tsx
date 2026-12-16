import React from 'react';

export type ActiveTab = 'reader' | 'audit' | 'style' | 'library';

interface TopBarProps {
  activeTab: ActiveTab;
  onSelectTab: (tab: ActiveTab) => void;
  onTriggerUpload: () => void;
}

const NAV_ITEMS: { id: ActiveTab; label: string }[] = [
  { id: 'reader', label: 'Читалка' },
  { id: 'audit', label: 'Аудит ИИ' },
  { id: 'style', label: 'Стиль и UI' },
  { id: 'library', label: 'Библиотека' },
];

export const TopBar: React.FC<TopBarProps> = ({
  activeTab,
  onSelectTab,
  onTriggerUpload,
}) => {
  return (
    <header className="sticky top-0 z-30 border-b border-[#E5E0D8] bg-[#FAF8F5]/95 backdrop-blur-sm dark:border-[#23262F] dark:bg-[#0D0E12]/95">
      <div className="mx-auto flex max-w-[1440px] items-center justify-between gap-8 px-6 py-3.5">
        <button
          type="button"
          onClick={() => onSelectTab('reader')}
          className="font-editorial text-2xl font-semibold tracking-tight text-[#181615] whitespace-nowrap shrink-0 focus-visible:outline-2 focus-visible:outline-offset-4 focus-visible:outline-[#D9381E] dark:text-[#F2EFE9]"
        >
          MangaReader
        </button>

        <nav className="flex items-center gap-6 overflow-x-auto" aria-label="Основная навигация">
          {NAV_ITEMS.map((item) => {
            const active = activeTab === item.id;
            return (
              <button
                key={item.id}
                type="button"
                onClick={() => onSelectTab(item.id)}
                className={`relative py-1.5 text-sm font-medium whitespace-nowrap shrink-0 transition-colors duration-150 focus-visible:outline-2 focus-visible:outline-offset-4 focus-visible:outline-[#D9381E] ${
                  active
                    ? 'text-[#181615] dark:text-[#F2EFE9]'
                    : 'text-[#6B655E] hover:text-[#181615] dark:text-[#9CA3AF] dark:hover:text-[#F2EFE9]'
                }`}
              >
                {item.label}
                {active && (
                  <span
                    aria-hidden="true"
                    className="absolute inset-x-0 -bottom-0.5 h-0.5 bg-[#D9381E]"
                  />
                )}
              </button>
            );
          })}
        </nav>

        <div className="shrink-0">
          <button
            type="button"
            onClick={onTriggerUpload}
            className="rounded-lg bg-[#D9381E] px-4 py-2 text-sm font-semibold text-white whitespace-nowrap shrink-0 transition-colors duration-150 hover:bg-[#B82D17] focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-[#D9381E]"
          >
            Загрузить страницы
          </button>
        </div>
      </div>
    </header>
  );
};
