/** @type {import('next').NextConfig} */
const nextConfig = {
  // The app's API routes proxy requests to llama.cpp without browser-side CORS.
  // The Next.js server still needs network access to the configured llama.cpp host.
  poweredByHeader: false,
};

export default nextConfig;
