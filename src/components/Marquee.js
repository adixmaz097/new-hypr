const ITEMS = [
  "3.25ms Built-in Embeddings",
  "Sub-20ms Vector Search",
  "97.5% Recall@10",
  "1 Link + 1 API Key",
  "Managed Valkey (Coming Soon)",
];

export default function Marquee() {
  const strip = (
    <>
      {ITEMS.map((item) => (
        <span className="marquee-item" key={item}>
          {item}
        </span>
      ))}
    </>
  );

  return (
    <div className="marquee" aria-hidden="true">
      <div className="marquee-track">
        {strip}
        {strip}
        {strip}
        {strip}
      </div>
    </div>
  );
}
