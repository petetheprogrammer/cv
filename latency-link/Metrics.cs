using System;
using System.Collections.Generic;
using System.Linq;

namespace LinkPilot
{
    public sealed class ProbeSample
    {
        public DateTime TimeUtc { get; set; }
        public double? Milliseconds { get; set; }
        public string Status { get; set; }
    }

    public sealed class ProbeStats
    {
        public int Sent { get; set; }
        public int Replies { get; set; }
        public double? Average { get; set; }
        public double? Minimum { get; set; }
        public double? P95 { get; set; }
        public double? Jitter { get; set; }
        public double UnansweredPercent { get { return Sent == 0 ? 0 : 100.0 * (Sent - Replies) / Sent; } }
    }

    public sealed class ProbeSeries
    {
        public readonly List<ProbeSample> Samples = new List<ProbeSample>();
        public void Add(double? milliseconds, string status)
        {
            Samples.Add(new ProbeSample { TimeUtc = DateTime.UtcNow, Milliseconds = milliseconds, Status = status });
            if (Samples.Count > 120) Samples.RemoveAt(0);
        }
        public ProbeStats Stats()
        {
            var values = Samples.Where(x => x.Milliseconds.HasValue).Select(x => x.Milliseconds.Value).OrderBy(x => x).ToArray();
            var changes = new List<double>();
            for (int i = 1; i < Samples.Count; i++)
                if (Samples[i].Milliseconds.HasValue && Samples[i - 1].Milliseconds.HasValue)
                    changes.Add(Math.Abs(Samples[i].Milliseconds.Value - Samples[i - 1].Milliseconds.Value));
            return new ProbeStats {
                Sent = Samples.Count, Replies = values.Length,
                Average = values.Length == 0 ? (double?)null : values.Average(),
                Minimum = values.Length == 0 ? (double?)null : values[0],
                P95 = values.Length == 0 ? (double?)null : values[(int)Math.Ceiling(values.Length * 0.95) - 1],
                Jitter = changes.Count == 0 ? (double?)null : changes.Average()
            };
        }
    }
}
