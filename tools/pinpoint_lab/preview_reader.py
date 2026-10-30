"""Private lab entry for the shared Apollo preview reader."""
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))
from apollo_cv.pitch_preview import *
if __name__ == "__main__":
    main()
