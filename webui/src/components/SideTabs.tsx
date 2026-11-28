import type { ReactNode } from 'react';
import { PageId } from '../lib/types';
import { groupOf } from '../lib/nav';

interface SideTabsProps {
  activePage: PageId;
  setActivePage: (page: PageId) => void;
  children: ReactNode;
}

/* Left navigation menu and right panel; omits the menu when a group has a single screen. */
export function SideTabs({ activePage, setActivePage, children }: SideTabsProps) {
  const group = groupOf(activePage);
  if (group.items.length < 2) {
    return (
      <div className="side-layout">
        <div className="side-content solo">{children}</div>
      </div>
    );
  }

  return (
    <div className="side-layout">
      <nav className="side-menu">
        <div className="side-menu-list">
          {group.items.map((item) => (
            <button
              key={item.id}
              className={`side-menu-btn ${item.id === activePage ? 'active' : ''}`}
              onClick={() => setActivePage(item.id)}
            >
              {item.label}
            </button>
          ))}
        </div>
      </nav>
      <div className="side-content">{children}</div>
    </div>
  );
}
