#!/usr/bin/env python3
"""
Swim stroke classifier from IMU clips / raw CSV.

Prefer labeled clips in ml/data/clips/ (user-trimmed characteristic waves).
Falls back to ml/data/raw/ if clips are empty.

Usage:
  cd ml
  python3 -m venv .venv && source .venv/bin/activate
  pip install -r requirements.txt
  python train_classify.py
  python train_classify.py --predict path/to/file.csv
"""

from __future__ import annotations

import argparse
import re
from pathlib import Path
from typing import List, Optional, Tuple

import joblib
import numpy as np
import pandas as pd
from sklearn.ensemble import RandomForestClassifier
from sklearn.metrics import classification_report, confusion_matrix
from sklearn.model_selection import train_test_split
from sklearn.pipeline import Pipeline
from sklearn.preprocessing import StandardScaler

ROOT = Path(__file__).resolve().parent
CLIPS = ROOT / "data" / "clips"
RAW = ROOT / "data" / "raw"
MODELS = ROOT / "models"
LABELS = ("freestyle", "breaststroke", "backstroke", "butterfly")

# ~2 s windows @ 50 Hz, 50% overlap
WIN = 100
HOP = 50


def label_from_name(path: Path, df: pd.DataFrame) -> Optional[str]:
    if "label" in df.columns:
        vals = df["label"].dropna().astype(str).str.lower().unique()
        for v in vals:
            if v in LABELS:
                return v
    m = re.search(r"(freestyle|breaststroke|backstroke|butterfly)", path.name, re.I)
    if m:
        return m.group(1).lower()
    return None


def load_csv(path: Path) -> Optional[Tuple[pd.DataFrame, str]]:
    try:
        df = pd.read_csv(path)
    except Exception as e:
        print(f"skip {path.name}: {e}")
        return None
    need = {"ax", "ay", "az"}
    if not need.issubset(df.columns):
        print(f"skip {path.name}: missing ax/ay/az")
        return None
    lab = label_from_name(path, df)
    if not lab:
        print(f"skip {path.name}: no stroke label")
        return None
    return df, lab


def feat_window(x: np.ndarray) -> np.ndarray:
    """x: (T, C) accel (+ optional gyro)."""
    feats = []
    for c in range(x.shape[1]):
        s = x[:, c]
        feats.extend(
            [
                float(np.mean(s)),
                float(np.std(s)),
                float(np.min(s)),
                float(np.max(s)),
                float(np.percentile(s, 25)),
                float(np.percentile(s, 75)),
                float(np.sqrt(np.mean(s**2))),
            ]
        )
        spec = np.abs(np.fft.rfft(s - np.mean(s)))
        feats.append(float(np.argmax(spec)) / max(len(s), 1))
    mag = np.linalg.norm(x[:, :3], axis=1)
    feats.extend(
        [
            float(np.mean(mag)),
            float(np.std(mag)),
            float(np.max(mag)),
            float(np.sqrt(np.mean(mag**2))),
        ]
    )
    if x.shape[1] >= 3:
        feats.append(float(np.corrcoef(x[:, 0], x[:, 1])[0, 1]))
        feats.append(float(np.corrcoef(x[:, 0], x[:, 2])[0, 1]))
        feats.append(float(np.corrcoef(x[:, 1], x[:, 2])[0, 1]))
    return np.nan_to_num(np.array(feats, dtype=np.float64), nan=0.0, posinf=0.0, neginf=0.0)


def windows_from_df(df: pd.DataFrame, label: str) -> Tuple[List[np.ndarray], List[str]]:
    cols = [c for c in ("ax", "ay", "az", "gx", "gy", "gz") if c in df.columns]
    arr = df[cols].to_numpy(dtype=np.float64)
    Xs, ys = [], []
    if len(arr) < WIN:
        pad = np.zeros((WIN, arr.shape[1]))
        pad[: len(arr)] = arr
        Xs.append(feat_window(pad))
        ys.append(label)
        return Xs, ys
    for i in range(0, len(arr) - WIN + 1, HOP):
        Xs.append(feat_window(arr[i : i + WIN]))
        ys.append(label)
    return Xs, ys


def collect_dataset(prefer_clips: bool = True) -> Tuple[np.ndarray, np.ndarray]:
    files: List[Path] = []
    if prefer_clips and CLIPS.is_dir():
        found = sorted(CLIPS.glob("*.csv"))
        if found:
            files = found
            print(f"Using {len(files)} clip(s) from {CLIPS}")
    if not files and RAW.is_dir():
        files = sorted(RAW.glob("*.csv"))
        print(f"Using {len(files)} raw file(s) from {RAW}")

    Xs, ys = [], []
    for path in files:
        loaded = load_csv(path)
        if not loaded:
            continue
        df, lab = loaded
        wx, wy = windows_from_df(df, lab)
        Xs.extend(wx)
        ys.extend(wy)
        print(f"  {path.name}: label={lab} windows={len(wx)} rows={len(df)}")

    if not Xs:
        raise SystemExit(
            "No training windows. Save clips via /imu-clip.html or record labeled CSV into ml/data/raw/"
        )
    return np.vstack(Xs), np.array(ys)


def train():
    X, y = collect_dataset(prefer_clips=True)
    counts = {lab: int(np.sum(y == lab)) for lab in LABELS}
    print("class counts (windows):", counts)
    present = [lab for lab in LABELS if counts.get(lab, 0) > 0]
    if len(present) < 2:
        raise SystemExit("Need at least 2 stroke classes. Clip more styles.")

    strat = y if min(counts[l] for l in present) >= 2 else None
    Xtr, Xte, ytr, yte = train_test_split(
        X, y, test_size=0.25, random_state=42, stratify=strat
    )

    pipe = Pipeline(
        [
            ("scaler", StandardScaler()),
            (
                "rf",
                RandomForestClassifier(
                    n_estimators=200,
                    max_depth=12,
                    min_samples_leaf=2,
                    random_state=42,
                    class_weight="balanced",
                ),
            ),
        ]
    )
    pipe.fit(Xtr, ytr)
    pred = pipe.predict(Xte)
    print("\n=== hold-out report ===")
    print(classification_report(yte, pred, zero_division=0))
    print("confusion:\n", confusion_matrix(yte, pred, labels=present))

    MODELS.mkdir(parents=True, exist_ok=True)
    out = MODELS / "stroke_rf.joblib"
    joblib.dump({"model": pipe, "labels": present, "win": WIN, "hop": HOP}, out)
    print(f"\nSaved {out}")


def predict_file(path: Path):
    bundle = joblib.load(MODELS / "stroke_rf.joblib")
    model = bundle["model"]
    loaded = load_csv(path)
    if not loaded:
        raise SystemExit("cannot load csv")
    df, file_lab = loaded
    Xs, _ = windows_from_df(df, file_lab or "freestyle")
    X = np.vstack(Xs)
    preds = model.predict(X)
    # majority vote
    vals, cnts = np.unique(preds, return_counts=True)
    best = vals[np.argmax(cnts)]
    print(f"file label hint={file_lab}  predicted={best}  votes={dict(zip(vals, cnts))}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--predict", type=Path, help="CSV to classify")
    args = ap.parse_args()
    if args.predict:
        predict_file(args.predict)
    else:
        train()


if __name__ == "__main__":
    main()
