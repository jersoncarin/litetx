import { LTX_MAX_CURVES, LtxModelConfig } from '../msp/litetxEngine';
import { clamp } from '../lib/util';
import { NumberInput } from '../components/NumberInput';
import { RadioActions } from '../hooks/useRadioActions';

interface CurvesPageProps {
  modelCfg: LtxModelConfig;
  // Kept in App so the selected curve survives switching pages
  selectedCurve: number;
  setSelectedCurve: (curve: number) => void;
  pushModelUpdate: RadioActions['pushModelUpdate'];
}

export function CurvesPage({ modelCfg, selectedCurve, setSelectedCurve, pushModelUpdate }: CurvesPageProps) {
  return (
    <div>
      <div className="section-header">
        <span className="comm-title">5-Point Curves (CV1–CV8)</span>
        <select value={selectedCurve} onChange={(e) => setSelectedCurve(+e.target.value)}>
          {Array.from({ length: LTX_MAX_CURVES }, (_, c) => (
            <option key={c} value={c}>
              CV{c + 1}
            </option>
          ))}
        </select>
      </div>

      <div style={{ display: 'grid', gridTemplateColumns: 'repeat(auto-fit, minmax(110px, 1fr))', gap: 12 }}>
        {['-100%', '-50%', '0%', '+50%', '+100%'].map((ptLabel, ptIdx) => (
          <div key={ptLabel} className="panel-box" style={{ textAlign: 'center' }}>
            <div style={{ fontWeight: 700, color: '#3358e0', marginBottom: 8 }}>{ptLabel}</div>
            <NumberInput
              min={-100}
              max={100}
              value={modelCfg.curves[selectedCurve][ptIdx]}
              onCommit={(parsed) => {
                const nextCurves = modelCfg.curves.map((row) => [...row]);
                nextCurves[selectedCurve][ptIdx] = clamp(parsed, -100, 100);
                pushModelUpdate({ ...modelCfg, curves: nextCurves });
              }}
            />
          </div>
        ))}
      </div>
    </div>
  );
}
