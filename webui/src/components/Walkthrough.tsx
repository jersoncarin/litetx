import { useCallback, useEffect, useRef, useState } from 'react';
import { PageId } from '../lib/types';
import { WALKTHROUGH_STEPS, WalkthroughStep } from '../walkthroughSteps';

interface WalkthroughProps {
  activePage: PageId;
  onNavigate: (page: PageId) => void;
  onClose: () => void;
}

const EDGE = 10;
const SPOT_PAD = 8;
const RETRY_DELAY_MS = 120;
const MAX_RETRIES = 25;
const TRACK_INTERVAL_MS = 500;

function clamp(value: number, min: number, max: number) {
  return Math.max(min, Math.min(max, value));
}

function resolveTarget(step: WalkthroughStep): HTMLElement | null {
  const target = step.target;
  if (!target) return null;
  if ('selector' in target) return document.querySelector<HTMLElement>(target.selector);

  const wanted = target.panelTitle.toLowerCase();
  const titles = Array.from(document.querySelectorAll<HTMLElement>('.comm-title'));
  const match = titles.find((el) => (el.textContent ?? '').trim().toLowerCase().includes(wanted));
  if (!match) return null;
  return (match.closest('.panel-box') as HTMLElement | null) ?? match.parentElement;
}

function sameRect(a: DOMRect | null, b: DOMRect) {
  return !!a && a.top === b.top && a.left === b.left && a.width === b.width && a.height === b.height;
}

/* Guided walkthrough: dims the page, spotlights the target of the current step and shows a card beside it.
 * The caller mounts it into document.body and makes the app root inert while it is open. */
export function Walkthrough({ activePage, onNavigate, onClose }: WalkthroughProps) {
  const [idx, setIdx] = useState(0);
  const [box, setBox] = useState<DOMRect | null>(null);
  const [cardH, setCardH] = useState(240);
  const cardRef = useRef<HTMLDivElement | null>(null);
  const step = WALKTHROUGH_STEPS[idx];

  const go = useCallback(
    (delta: number) => {
      const next = idx + delta;
      if (next < 0) return;
      if (next >= WALKTHROUGH_STEPS.length) {
        onClose();
        return;
      }
      setIdx(next);
    },
    [idx, onClose],
  );

  /* Keyboard: Esc closes, arrow keys move between steps, Tab stays inside the card. */
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Escape') {
        e.preventDefault();
        onClose();
        return;
      }
      if (e.key === 'ArrowRight') {
        e.preventDefault();
        go(1);
        return;
      }
      if (e.key === 'ArrowLeft') {
        e.preventDefault();
        go(-1);
        return;
      }
      if (e.key === 'Tab' && cardRef.current) {
        const buttons = Array.from(cardRef.current.querySelectorAll<HTMLElement>('button:not(:disabled)'));
        if (buttons.length === 0) return;
        const first = buttons[0];
        const last = buttons[buttons.length - 1];
        if (e.shiftKey && (document.activeElement === first || document.activeElement === cardRef.current)) {
          e.preventDefault();
          last.focus();
        } else if (!e.shiftKey && document.activeElement === last) {
          e.preventDefault();
          first.focus();
        }
      }
    };
    window.addEventListener('keydown', onKey, true);
    return () => window.removeEventListener('keydown', onKey, true);
  }, [go, onClose]);

  /* Open the page of the step, find its target and keep the spotlight on it while the layout moves. */
  useEffect(() => {
    const cur = WALKTHROUGH_STEPS[idx];
    setBox(null);
    if (cur.page && cur.page !== activePage) {
      onNavigate(cur.page);
      return;
    }
    if (!cur.target) return;

    let cancelled = false;
    let tries = 0;
    const measure = () => {
      const el = resolveTarget(cur);
      if (!el) return;
      const next = el.getBoundingClientRect();
      setBox((prev) => (sameRect(prev, next) ? prev : next));
    };
    const locate = () => {
      if (cancelled) return;
      const el = resolveTarget(cur);
      if (el) {
        el.scrollIntoView({ block: 'nearest', inline: 'nearest' });
        window.requestAnimationFrame(() => {
          if (!cancelled) measure();
        });
      } else if (tries < MAX_RETRIES) {
        tries += 1;
        window.setTimeout(locate, RETRY_DELAY_MS);
      }
    };
    locate();
    const timer = window.setInterval(measure, TRACK_INTERVAL_MS);
    window.addEventListener('scroll', measure, true);
    window.addEventListener('resize', measure);
    return () => {
      cancelled = true;
      window.clearInterval(timer);
      window.removeEventListener('scroll', measure, true);
      window.removeEventListener('resize', measure);
    };
  }, [idx, activePage, onNavigate]);

  /* Measure the card so it can sit above or below the target without leaving the viewport. */
  useEffect(() => {
    if (cardRef.current) setCardH(cardRef.current.offsetHeight);
  }, [idx, box]);

  /* Move focus to the card on every step so screen readers announce the new text. */
  useEffect(() => {
    if (cardRef.current) cardRef.current.focus();
  }, [idx]);

  const vw = window.innerWidth;
  const vh = window.innerHeight;
  const cardHeight = Math.min(cardH, vh - 2 * EDGE);
  const cardWidth = Math.min(390, vw - 2 * EDGE);
  let cardLeft = (vw - cardWidth) / 2;
  let cardTop = Math.max(EDGE, (vh - cardHeight) / 2);

  if (box) {
    const below = box.bottom + 16;
    const above = box.top - 16 - cardHeight;
    const centeredLeft = clamp(box.left + box.width / 2 - cardWidth / 2, EDGE, vw - cardWidth - EDGE);
    if (step.popoverRight && box.right + 16 + cardWidth <= vw - EDGE) {
      cardLeft = box.right + 16;
      cardTop = clamp(box.top - 8, EDGE, vh - cardHeight - EDGE);
    } else if (below + cardHeight <= vh - EDGE) {
      cardLeft = centeredLeft;
      cardTop = below;
    } else if (above >= EDGE) {
      cardLeft = centeredLeft;
      cardTop = above;
    }
    // Neither side has room: keep the centred fallback.
  }

  const isLast = idx === WALKTHROUGH_STEPS.length - 1;

  return (
    <div className="walkthrough-root">
      {box ? (
        <div
          className="walkthrough-spotlight"
          style={{
            left: box.left - SPOT_PAD,
            top: box.top - SPOT_PAD,
            width: box.width + 2 * SPOT_PAD,
            height: box.height + 2 * SPOT_PAD,
          }}
        />
      ) : (
        <div className="walkthrough-dim" />
      )}

      <div
        ref={cardRef}
        className="walkthrough-card"
        role="dialog"
        aria-modal="true"
        aria-labelledby="walkthrough-title"
        tabIndex={-1}
        style={{ left: cardLeft, top: cardTop, maxHeight: vh - 2 * EDGE }}
      >
        <div className="walkthrough-head">
          <span className="walkthrough-step">
            Step {idx + 1} of {WALKTHROUGH_STEPS.length}
          </span>
          <button type="button" className="walkthrough-skip" onClick={onClose}>
            Skip walkthrough
          </button>
        </div>

        <div id="walkthrough-title" className="walkthrough-title">
          {step.title}
        </div>
        <div className="walkthrough-body">{step.body}</div>

        <div className="walkthrough-foot">
          {idx > 0 && (
            <button type="button" className="small-btn ghost" onClick={() => go(-1)}>
              Back
            </button>
          )}
          <span className="walkthrough-hint">Esc closes the walkthrough</span>
          <button type="button" className="small-btn walkthrough-next" onClick={() => go(1)}>
            {isLast ? 'Finish' : 'Next'}
          </button>
        </div>
      </div>
    </div>
  );
}
