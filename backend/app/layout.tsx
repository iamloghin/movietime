import type { Metadata } from "next";
import "./globals.css";

export const metadata: Metadata = {
  title: "MovieTime Admin",
  description: "MovieTime profile sync admin panel",
};

export default function RootLayout({ children }: { children: React.ReactNode }) {
  return (
    <html lang="en">
      <body>{children}</body>
    </html>
  );
}
