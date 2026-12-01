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
      <head>
        <script
          dangerouslySetInnerHTML={{
            __html:
              'try{var t=localStorage.getItem("hv-theme");if(t!=="dark"){t="light"}document.documentElement.setAttribute("data-theme",t)}catch(e){document.documentElement.setAttribute("data-theme","light")}',
          }}
        />
      </head>
      <body>{children}</body>
    </html>
  );
}
