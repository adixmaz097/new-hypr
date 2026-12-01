import "./globals.css";

export const metadata = {
  title: {
    default: "HyprVector — The Backend Built for AI Agents & Apps",
    template: "%s · HyprVector",
  },
  description:
    "HyprVector combines vector storage and built-in Artificial Intelligence (AI) embeddings behind one API link and key — retrieve grounded context in milliseconds.",
  icons: {
    icon: "/logo.png",
    apple: "/logo.png",
  },
};

export default function RootLayout({ children }) {
  return (
    <html lang="en">
      <body>{children}</body>
    </html>
  );
}
