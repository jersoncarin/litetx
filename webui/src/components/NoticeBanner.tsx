interface NoticeBannerProps {
  notice: string;
  setNotice: (notice: string) => void;
}

export function NoticeBanner({ notice, setNotice }: NoticeBannerProps) {
  return (
    <div
      style={{
        background: '#eaf1ff',
        color: '#3358e0',
        padding: '8px 14px',
        borderRadius: 8,
        marginBottom: 14,
        fontSize: '0.9em',
        fontWeight: 600,
        display: 'flex',
        justifyContent: 'space-between',
        alignItems: 'center',
      }}
    >
      <span>{notice}</span>
      <button className="small-btn ghost" onClick={() => setNotice('')}>
        OK
      </button>
    </div>
  );
}
