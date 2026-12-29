export function Clapperboard({ size = 36 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 64 64" aria-hidden="true">
      <rect x="6" y="22" width="52" height="34" rx="5" fill="#102016" stroke="#33BE61" strokeWidth="3" />
      <path d="M8 22 L18 8 H30 L20 22 Z" fill="#33BE61" />
      <path d="M24 22 L34 8 H46 L36 22 Z" fill="#e8f2ec" />
      <path d="M40 22 L50 8 H58 L52 22 Z" fill="#33BE61" />
      <rect x="8" y="8" width="48" height="14" rx="3" fill="none" stroke="#33BE61" strokeWidth="3" />
      <circle cx="20" cy="39" r="3" fill="#33BE61" />
      <rect x="28" y="34" width="22" height="4" rx="2" fill="#33BE61" />
      <rect x="28" y="42" width="16" height="4" rx="2" fill="#9fd9b3" />
    </svg>
  );
}
