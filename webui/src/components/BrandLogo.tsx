import { APP_VERSION } from '../lib/constants';

interface BrandLogoProps {
  variant?: 'bar' | 'card'; // dark top bar, or the white connect card
}

/* LiteTX logo: a transmitter mark (antenna dot + two signal arcs), the name with the version,
 * and the "Keep it simple!" tagline underneath. */
export function BrandLogo({ variant = 'bar' }: BrandLogoProps) {
  return (
    <a href="/" className={`brand brand-${variant}`} title="LiteTX Home">
      <svg className="brand-mark" viewBox="0 0 40 40" aria-hidden="true">
        <defs>
          <linearGradient id="ltx-brand-grad" x1="0" y1="0" x2="1" y2="1">
            <stop offset="0%" stopColor="#4f8cff" />
            <stop offset="100%" stopColor="#3358e0" />
          </linearGradient>
        </defs>
        <rect width="40" height="40" rx="10" fill="url(#ltx-brand-grad)" />
        <circle cx="13" cy="27" r="3.4" fill="#fff" />
        <path d="M13 19a8 8 0 0 1 8 8" fill="none" stroke="#fff" strokeWidth="3.2" strokeLinecap="round" />
        <path
          d="M13 11.5a15.5 15.5 0 0 1 15.5 15.5"
          fill="none"
          stroke="#fff"
          strokeWidth="3.2"
          strokeLinecap="round"
        />
      </svg>
      <div className="brand-text">
        <div className="brand-line">
          <span className="brand-title">LiteTX</span>
          <span className="brand-version">v{APP_VERSION}</span>
        </div>
        <span className="brand-tagline">Keep it simple!</span>
      </div>
    </a>
  );
}
