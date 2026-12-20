<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">
  <title>Mindarchy</title>
  <desc>A highlighted root node branches into two square ideas on a rounded tile.</desc>
  <defs>
    <linearGradient id="main" gradientUnits="userSpaceOnUse" x1="152" y1="120" x2="256" y2="312">
      <stop stop-color="{{ icon_main_end }}"/>
      <stop offset="1" stop-color="{{ icon_main }}"/>
    </linearGradient>
  </defs>
  <rect x="48" y="54" width="416" height="416" rx="94" fill="{{ icon_shadow }}"/>
  <rect x="48" y="44" width="416" height="416" rx="94" fill="{{ icon_body }}" stroke="{{ icon_edge }}" stroke-width="4"/>

  <g fill="{{ icon_shadow }}" transform="translate(0 8)">
    <rect x="110" y="120" width="84" height="84" rx="10"/>
    <rect x="318" y="120" width="84" height="84" rx="10"/>
    <rect x="206" y="308" width="100" height="86" rx="11"/>
  </g>
  <!-- Keep the two stems separate all the way down to the root. -->
  <path d="M152 178L218 213Q226 217 226 226V326 M360 178L294 213Q286 217 286 226V326"
        fill="none" stroke="url(#main)" stroke-width="30"/>
  <rect x="110" y="120" width="84" height="84" rx="10" fill="url(#main)"/>
  <rect x="318" y="120" width="84" height="84" rx="10" fill="url(#main)"/>
  <rect x="206" y="308" width="100" height="86" rx="11" fill="{{ icon_mark }}"/>
</svg>
