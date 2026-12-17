// Convex transverse bump. Rendering, ray tests and contacts use the same hull.
function rallyBumpHull(x,y,z) {
  const edge=Array.from({length:13},(_,i)=>{const u=i/6-1;return [u*x,y*(1-2*u*u)];});
  const n=edge.length, vertices=[...edge.map(([a,b])=>[a,b,-z]),...edge.map(([a,b])=>[a,b,z])];
  const faces=[edge.map((_,i)=>i),edge.map((_,i)=>2*n-i-1)];
  for(let i=0;i<n;i++){const j=(i+1)%n;faces.push([i,i+n,j+n,j]);}
  return {vertices,faces};
}
