// Reduced detail levels for the Naboo meshes: quadric error edge collapse (Garland & Heckbert) on a welded surface.
//   simplify_lod.exe <in.bin> <out.bin>
// in.bin : int32 nV, nT, nTargets; int32 targets[nTargets] (triangle counts, falling); float pos[nV*3];
//          int32 tri[nT*3] (welded vertex indices); int32 group[nT] (material: edges between two are kept);
//          int32 nSeam; int32 seam[nSeam*2] (UV seams: welded vertex pairs whose two sides carry different UVs)
// out.bin: per target: int32 nT'; then int32 tri[nT'*3] (indices into the input vertices) and int32 src[nT']
//          (the input triangle each output triangle is: a collapse only moves corners, it never makes a face)
// Half-edge collapses only: every output vertex is an input vertex, so the reduced mesh stands on the source's own
// points. Boundaries, edges shared by more than two faces, sharp creases (over CREASE_DEG between the faces) and
// borders between materials are features: a vertex on one may only slide along it, and planes through them hold
// their outline. A collapse that turns a face over or makes a sliver is refused.
// UV seams are held hard: a vertex on one only slides along it, and where seams meet it stays. (Welding joins the two
// sides of a seam; a collapse across it made faces that span the texture from one side to the other: a dome mapped
// around its circle showed the whole strip smeared over one face, in streaks.)
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#define _USE_MATH_DEFINES
#include <cmath>
#include <vector>
#include <queue>
#include <algorithm>
#include <unordered_map>

static const double CREASE_DEG = 40.0;
static double FEATURE_W = 1000.0;		// weight of the planes along feature edges (argument 3)
static int HARD_FEATURES = 1;			// 1: feature vertices only slide along their feature (argument 4)

struct Quad {
	double q[10];
	Quad() { for ( int i = 0; i < 10; i++ ) q[i] = 0.0; }
	void addPlane( double a, double b, double c, double d, double w ) {
		q[0] += w*a*a; q[1] += w*a*b; q[2] += w*a*c; q[3] += w*a*d;
		q[4] += w*b*b; q[5] += w*b*c; q[6] += w*b*d;
		q[7] += w*c*c; q[8] += w*c*d; q[9] += w*d*d;
	}
	void add( const Quad &o ) { for ( int i = 0; i < 10; i++ ) q[i] += o.q[i]; }
	double eval( const double *p ) const {
		const double x = p[0], y = p[1], z = p[2];
		return q[0]*x*x + 2*q[1]*x*y + 2*q[2]*x*z + 2*q[3]*x + q[4]*y*y + 2*q[5]*y*z + 2*q[6]*y + q[7]*z*z + 2*q[8]*z + q[9];
	}
};

struct Cand {
	double cost; int u, v; unsigned su, sv;
	bool operator<( const Cand &o ) const { return cost > o.cost; }
};

static int nV, nT;
static std::vector<double> P;
static std::vector<int> T, G;
static std::vector<char> alive;
static std::vector<std::vector<int>> vf;		// faces around a vertex (may hold dead ones)
static std::vector<unsigned> stamp;
static std::vector<Quad> Q;
static std::vector<int> featureCount;			// feature edges at a vertex
static std::unordered_map<uint64_t, char> featureEdge;
static std::vector<std::vector<int>> fnb;		// feature neighbours of a vertex
static std::vector<int> seamCount;				// UV seam edges at a vertex
static std::unordered_map<uint64_t, char> seamEdge;
static std::vector<std::vector<int>> snb;		// seam neighbours of a vertex

static inline uint64_t ekey( int a, int b ) { if ( a > b ) std::swap( a, b ); return ( (uint64_t)(uint32_t)a << 32 ) | (uint32_t)b; }

static void faceNormal( int f, double *n, double *area ) {
	const double *a = &P[T[f*3]*3], *b = &P[T[f*3+1]*3], *c = &P[T[f*3+2]*3];
	double e1[3] = { b[0]-a[0], b[1]-a[1], b[2]-a[2] }, e2[3] = { c[0]-a[0], c[1]-a[1], c[2]-a[2] };
	n[0] = e1[1]*e2[2]-e1[2]*e2[1]; n[1] = e1[2]*e2[0]-e1[0]*e2[2]; n[2] = e1[0]*e2[1]-e1[1]*e2[0];
	double l = sqrt( n[0]*n[0]+n[1]*n[1]+n[2]*n[2] );
	if ( area ) *area = 0.5 * l;
	if ( l > 0 ) { n[0] /= l; n[1] /= l; n[2] /= l; }
}

// normal of face f with vertex u moved to the position of v; returns false if it degenerates
static bool movedNormal( int f, int u, int v, double *n, double *quality ) {
	const double *p[3];
	for ( int k = 0; k < 3; k++ ) { int w = T[f*3+k]; p[k] = &P[( w == u ? v : w )*3]; }
	double e1[3] = { p[1][0]-p[0][0], p[1][1]-p[0][1], p[1][2]-p[0][2] }, e2[3] = { p[2][0]-p[0][0], p[2][1]-p[0][1], p[2][2]-p[0][2] };
	n[0] = e1[1]*e2[2]-e1[2]*e2[1]; n[1] = e1[2]*e2[0]-e1[0]*e2[2]; n[2] = e1[0]*e2[1]-e1[1]*e2[0];
	double l = sqrt( n[0]*n[0]+n[1]*n[1]+n[2]*n[2] );
	if ( l <= 1e-20 ) return false;
	n[0] /= l; n[1] /= l; n[2] /= l;
	double e3[3] = { p[2][0]-p[1][0], p[2][1]-p[1][1], p[2][2]-p[1][2] };
	double s = e1[0]*e1[0]+e1[1]*e1[1]+e1[2]*e1[2] + e2[0]*e2[0]+e2[1]*e2[1]+e2[2]*e2[2] + e3[0]*e3[0]+e3[1]*e3[1]+e3[2]*e3[2];
	*quality = s > 0 ? 6.9282 * ( 0.5 * l ) / s : 0;		// 1 for an equilateral triangle
	return true;
}

static long rej[5];
static bool collapseCost( int u, int v, double *cost ) {
	// u slides onto v
	if ( HARD_FEATURES && featureCount[u] > 0 && !featureEdge.count( ekey( u, v ) ) ) { rej[0]++; return false; }
	if ( HARD_FEATURES && featureCount[u] > 2 ) return false;		// corners of features stay
	if ( seamCount[u] > 0 && ( seamCount[u] > 2 || !seamEdge.count( ekey( u, v ) ) ) ) { rej[4]++; return false; }
	Quad q = Q[u]; q.add( Q[v] );
	double c = q.eval( &P[v*3] );
	for ( int f : vf[u] ) {
		if ( !alive[f] ) continue;
		const int a = T[f*3], b = T[f*3+1], d = T[f*3+2];
		if ( a == v || b == v || d == v ) continue;		// removed by the collapse
		double n0[3], n1[3], qual;
		faceNormal( f, n0, nullptr );
		if ( !movedNormal( f, u, v, n1, &qual ) ) { rej[1]++; return false; }
		if ( n0[0]*n1[0]+n0[1]*n1[1]+n0[2]*n1[2] < 0.3 ) { rej[2]++; return false; }
		if ( qual < 0.02 ) { rej[3]++; return false; }
	}
	*cost = c < 0 ? 0 : c;
	return true;
}

static void pushEdges( std::priority_queue<Cand> &pq, int u ) {
	std::vector<int> nb;
	for ( int f : vf[u] ) {
		if ( !alive[f] ) continue;
		for ( int k = 0; k < 3; k++ ) if ( T[f*3+k] != u ) nb.push_back( T[f*3+k] );
	}
	std::sort( nb.begin(), nb.end() ); nb.erase( std::unique( nb.begin(), nb.end() ), nb.end() );
	for ( int v : nb ) {
		double c;
		if ( collapseCost( u, v, &c ) ) pq.push( { c, u, v, stamp[u], stamp[v] } );
		if ( collapseCost( v, u, &c ) ) pq.push( { c, v, u, stamp[v], stamp[u] } );
	}
}

int main( int argc, char **argv ) {
	if ( argc < 3 ) { fprintf( stderr, "usage: simplify_lod in.bin out.bin [feature weight] [hard 0/1]\n" ); return 1; }
	if ( argc > 3 ) FEATURE_W = atof( argv[3] );
	if ( argc > 4 ) HARD_FEATURES = atoi( argv[4] );
	FILE *fi = fopen( argv[1], "rb" );
	if ( !fi ) { fprintf( stderr, "cannot open %s\n", argv[1] ); return 1; }
	int nTg;
	if ( fread( &nV, 4, 1, fi ) != 1 || fread( &nT, 4, 1, fi ) != 1 || fread( &nTg, 4, 1, fi ) != 1 ) return 1;
	std::vector<int> targets( nTg );
	fread( targets.data(), 4, nTg, fi );
	std::vector<float> pf( (size_t)nV * 3 );
	fread( pf.data(), 4, pf.size(), fi );
	T.resize( (size_t)nT * 3 ); G.resize( nT );
	fread( T.data(), 4, T.size(), fi ); fread( G.data(), 4, G.size(), fi );
	int nSeam = 0;
	if ( fread( &nSeam, 4, 1, fi ) != 1 ) nSeam = 0;
	std::vector<int> seams( (size_t)nSeam * 2 );
	if ( nSeam ) fread( seams.data(), 4, seams.size(), fi );
	fclose( fi );
	seamCount.assign( nV, 0 ); snb.assign( nV, {} );
	for ( int i = 0; i < nSeam; i++ ) {
		const int a = seams[i*2], b = seams[i*2+1];
		if ( a == b || seamEdge.count( ekey( a, b ) ) ) continue;
		seamEdge[ekey( a, b )] = 1; seamCount[a]++; seamCount[b]++; snb[a].push_back( b ); snb[b].push_back( a );
	}
	P.assign( pf.begin(), pf.end() );

	alive.assign( nT, 1 ); vf.assign( nV, {} ); stamp.assign( nV, 0 ); Q.assign( nV, Quad() ); featureCount.assign( nV, 0 ); fnb.assign( nV, {} );
	for ( int f = 0; f < nT; f++ ) {
		const int a = T[f*3], b = T[f*3+1], c = T[f*3+2];
		if ( a == b || b == c || a == c ) { alive[f] = 0; continue; }
		for ( int k = 0; k < 3; k++ ) vf[T[f*3+k]].push_back( f );
		double n[3], area; faceNormal( f, n, &area );
		const double *p = &P[a*3];
		const double d = -( n[0]*p[0]+n[1]*p[1]+n[2]*p[2] );
		for ( int k = 0; k < 3; k++ ) Q[T[f*3+k]].addPlane( n[0], n[1], n[2], d, area );
	}
	// edges and their faces
	std::unordered_map<uint64_t, std::vector<int>> ef;
	for ( int f = 0; f < nT; f++ ) {
		if ( !alive[f] ) continue;
		for ( int k = 0; k < 3; k++ ) ef[ekey( T[f*3+k], T[f*3+(k+1)%3] )].push_back( f );
	}
	const double cosCrease = cos( CREASE_DEG * 3.14159265358979 / 180.0 );
	for ( auto &e : ef ) {
		const std::vector<int> &fs = e.second;
		bool feat = fs.size() != 2;
		if ( !feat ) {
			double n0[3], n1[3]; faceNormal( fs[0], n0, nullptr ); faceNormal( fs[1], n1, nullptr );
			feat = ( n0[0]*n1[0]+n0[1]*n1[1]+n0[2]*n1[2] ) < cosCrease || G[fs[0]] != G[fs[1]];
		}
		if ( !feat ) continue;
		const int a = (int)( e.first >> 32 ), b = (int)( e.first & 0xffffffffu );
		featureEdge[e.first] = 1; featureCount[a]++; featureCount[b]++; fnb[a].push_back( b ); fnb[b].push_back( a );
		// planes through the edge, at right angles to each face beside it, hold the outline
		const double *pa = &P[a*3], *pb = &P[b*3];
		double ed[3] = { pb[0]-pa[0], pb[1]-pa[1], pb[2]-pa[2] };
		const double len2 = ed[0]*ed[0]+ed[1]*ed[1]+ed[2]*ed[2];
		for ( int f : fs ) {
			double n[3]; faceNormal( f, n, nullptr );
			double m[3] = { ed[1]*n[2]-ed[2]*n[1], ed[2]*n[0]-ed[0]*n[2], ed[0]*n[1]-ed[1]*n[0] };
			double l = sqrt( m[0]*m[0]+m[1]*m[1]+m[2]*m[2] );
			if ( l <= 0 ) continue;
			m[0] /= l; m[1] /= l; m[2] /= l;
			const double d = -( m[0]*pa[0]+m[1]*pa[1]+m[2]*pa[2] );
			Q[a].addPlane( m[0], m[1], m[2], d, FEATURE_W * len2 );
			Q[b].addPlane( m[0], m[1], m[2], d, FEATURE_W * len2 );
		}
	}

	int aliveCount = 0;
	for ( int f = 0; f < nT; f++ ) aliveCount += alive[f];
	std::priority_queue<Cand> pq;
	for ( int u = 0; u < nV; u++ ) if ( !vf[u].empty() ) pushEdges( pq, u );

	FILE *fo = fopen( argv[2], "wb" );
	if ( !fo ) return 1;
	for ( int ti = 0; ti < nTg; ti++ ) {
		while ( aliveCount > targets[ti] && !pq.empty() ) {
			Cand c = pq.top(); pq.pop();
			if ( stamp[c.u] != c.su || stamp[c.v] != c.sv ) continue;
			double cost;
			if ( !collapseCost( c.u, c.v, &cost ) ) continue;
			// collapse u onto v
			const int u = c.u, v = c.v;
			for ( int f : vf[u] ) {
				if ( !alive[f] ) continue;
				bool hasV = false;
				for ( int k = 0; k < 3; k++ ) if ( T[f*3+k] == v ) hasV = true;
				if ( hasV ) { alive[f] = 0; aliveCount--; continue; }
				for ( int k = 0; k < 3; k++ ) if ( T[f*3+k] == u ) T[f*3+k] = v;
				vf[v].push_back( f );
			}
			vf[u].clear();
			Q[v].add( Q[u] );
			// feature edges at u move to v
			for ( int o : fnb[u] ) {
				std::vector<int> &lo = fnb[o];
				lo.erase( std::remove( lo.begin(), lo.end(), u ), lo.end() );
				featureEdge.erase( ekey( o, u ) ); featureCount[o]--; featureCount[u]--;
				if ( o != v && !featureEdge.count( ekey( o, v ) ) ) {
					featureEdge[ekey( o, v )] = 1; featureCount[o]++; featureCount[v]++;
					lo.push_back( v ); fnb[v].push_back( o );
				}
			}
			fnb[u].clear();
			// seam edges at u move to v the same way
			for ( int o : snb[u] ) {
				std::vector<int> &lo = snb[o];
				lo.erase( std::remove( lo.begin(), lo.end(), u ), lo.end() );
				seamEdge.erase( ekey( o, u ) ); seamCount[o]--; seamCount[u]--;
				if ( o != v && !seamEdge.count( ekey( o, v ) ) ) {
					seamEdge[ekey( o, v )] = 1; seamCount[o]++; seamCount[v]++;
					lo.push_back( v ); snb[v].push_back( o );
				}
			}
			snb[u].clear();
			// compact v's face list
			std::vector<int> &l = vf[v];
			l.erase( std::remove_if( l.begin(), l.end(), []( int f ) { return !alive[f]; } ), l.end() );
			std::sort( l.begin(), l.end() ); l.erase( std::unique( l.begin(), l.end() ), l.end() );
			stamp[u]++; stamp[v]++;
			std::vector<int> nb;
			for ( int f : l ) for ( int k = 0; k < 3; k++ ) nb.push_back( T[f*3+k] );
			std::sort( nb.begin(), nb.end() ); nb.erase( std::unique( nb.begin(), nb.end() ), nb.end() );
			for ( int w : nb ) stamp[w]++;
			for ( int w : nb ) pushEdges( pq, w );
		}
		std::vector<int> outT, outS;
		for ( int f = 0; f < nT; f++ ) if ( alive[f] ) { outT.push_back( T[f*3] ); outT.push_back( T[f*3+1] ); outT.push_back( T[f*3+2] ); outS.push_back( f ); }
		const int n = (int)outS.size();
		fwrite( &n, 4, 1, fo ); fwrite( outT.data(), 4, outT.size(), fo ); fwrite( outS.data(), 4, outS.size(), fo );
	}
	fclose( fo );
	fprintf( stderr, "rejected: feature %ld degenerate %ld flip %ld sliver %ld seam %ld\n", rej[0], rej[1], rej[2], rej[3], rej[4] );
	return 0;
}
