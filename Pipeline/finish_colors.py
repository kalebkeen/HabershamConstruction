"""Exterior and interior finishes from the finish schedules on sheet G1.1 (each building has its own set).
Screen values for the Sherwin-Williams numbers are from a paint matching site, so they are close, not exact.
Classic Sand and Charleston White were not found there: their values are estimates.
Walls and ceilings went from Repose Gray (July 2026 set) to Origami White SW 7636 in the construction set of 10.23.26."""

GREEK_VILLA, RAINWASHED, ALABASTER, ORIGAMI_WHITE, CHARLESTON_WHITE, CHARLESTON_GREEN = '#f0ece2', '#c2cdc5', '#edeae0', '#e5e2da', '#f3f0e6', '#3c3f40'
DOVER_WHITE, GRECIAN_IVORY = '#f0eadc', '#d8cfbe'
SIDING = {**dict.fromkeys(('7', '9', '10', '12', '13'), DOVER_WHITE), **dict.fromkeys(('8', '11', '14', '15'), GRECIAN_IVORY)}
DOORS = {'7': '#9aabab',       # Dutch Tile Blue
         '8': '#cdcdb4',       # Acanthus
         '9': '#d6bcaa',       # Classic Sand
         '10': '#c4957a',      # Mellow Mauve
         '11': '#e4c495',      # Birdseye Maple
         '12': '#546670',      # Needlepoint Navy
         '13': '#acb19f',      # Cascade Green
         '14': '#c2ccc4',      # Copen Blue
         '15': '#8b7d7b'}      # Renwick Heather
PAINT = {'exterior_trim': CHARLESTON_WHITE, 'soffit': CHARLESTON_WHITE, 'fascia': CHARLESTON_WHITE, 'balcony': CHARLESTON_WHITE, 'rails': ALABASTER, 'drywall': ORIGAMI_WHITE}
