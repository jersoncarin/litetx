import { useRef } from 'react';
import { PageId } from '../lib/types';
import { GroupId, NAV_GROUPS, groupOf } from '../lib/nav';

interface MenuBarProps {
  activePage: PageId;
  setActivePage: (page: PageId) => void;
}

/* Top menu: one button per group. Opening a group returns to the side-menu entry used last in it. */
export function MenuBar({ activePage, setActivePage }: MenuBarProps) {
  const lastInGroup = useRef<Partial<Record<GroupId, PageId>>>({});
  const activeGroup = groupOf(activePage);
  lastInGroup.current[activeGroup.id] = activePage;

  return (
    <div className="menu-section">
      <div className="menu-bar">
        {NAV_GROUPS.map((g) => (
          <button
            key={g.id}
            className={`menu-btn ${activeGroup.id === g.id ? 'active' : ''}`}
            onClick={() => setActivePage(lastInGroup.current[g.id] ?? g.items[0].id)}
          >
            {g.label}
          </button>
        ))}
      </div>
    </div>
  );
}
