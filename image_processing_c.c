#include <math.h>
#include <string.h>
#include <stdlib.h>

#include <omp.h>

#include "ppm.h"

// Image from:
// http://7-themes.com/6971875-funny-flowers-pictures.html

typedef struct {
     double red,green,blue;
} AccuratePixel;

typedef struct {
     int x, y;
     AccuratePixel *data;
} AccurateImage;

// Convert ppm to high precision format.
AccurateImage *convertToAccurateImage(PPMImage *image) {
	// Make a copy
	AccurateImage *imageAccurate;
	imageAccurate = (AccurateImage *)malloc(sizeof(AccurateImage));
	imageAccurate->data = (AccuratePixel*)malloc(image->x * image->y * sizeof(AccuratePixel));
	for(int i = 0; i < image->x * image->y; i++) {
		imageAccurate->data[i].red   = (double) image->data[i].red;
		imageAccurate->data[i].green = (double) image->data[i].green;
		imageAccurate->data[i].blue  = (double) image->data[i].blue;
	}
	imageAccurate->x = image->x;
	imageAccurate->y = image->y;
	
	return imageAccurate;
}

PPMImage * convertToPPPMImage(AccurateImage *imageIn) {
    PPMImage *imageOut;
    imageOut = (PPMImage *)malloc(sizeof(PPMImage));
    imageOut->data = (PPMPixel*)malloc(imageIn->x * imageIn->y * sizeof(PPMPixel));

    imageOut->x = imageIn->x;
    imageOut->y = imageIn->y;

    for(int i = 0; i < imageIn->x * imageIn->y; i++) {
        imageOut->data[i].red = imageIn->data[i].red;
        imageOut->data[i].green = imageIn->data[i].green;
        imageOut->data[i].blue = imageIn->data[i].blue;
    }
    return imageOut;
}

// Blur helper functions
// Set colour
static inline void setPixelColour(AccurateImage *image, int colourType, int pixel, double val) {

	switch(colourType) {

		case 0:
			image->data[pixel].red = val;
			break;
		case 1:
			image->data[pixel].green = val;
			break;
		case 2:
			image->data[pixel].blue = val;
			break;
		default:
			break;
	}
}

// Get colour
static inline double getPixelColour(AccurateImage *image, int colourType, int pixel) {

	switch(colourType) {

		case 0:
			return image->data[pixel].red;
		case 1:
			return image->data[pixel].green;
		case 2:
			return image->data[pixel].blue;
		default:
			return 0.0;
	}
}

// Transpose function for better cache locality for blurY
static void transpose(AccurateImage *imageOut, AccurateImage *imageIn, int colourType) {

	int inputW = imageIn->x;
	int inputH = imageIn->y;

	for (int y = 0; y < inputH; y++) {

		for (int x = 0; x < inputW; x++) {

			int outputPixel = x * inputH + y;
			int inputPixel = y * inputW + x;
			
			double inputPixelValue = getPixelColour(imageIn, colourType, inputPixel);
			setPixelColour(imageOut, colourType, outputPixel, inputPixelValue);
		}
	}
}


// Blur horizontal lines (rows) first with a sliding window approach
void blurX(AccurateImage *imageOut, AccurateImage *imageIn, int colourType, int size) {

	int h = imageIn->y;
	int w = imageIn->x;

	for (int y = 0; y < h; y++) {

		int countIncluded = 0;
		double sum = 0.0;

		// Summarize pixel values across first window
		for (int x = -size; x <= size; x++) {

			if (x < 0 || x >= w) continue;

			int pixelOffset = x + y * w;
			sum += getPixelColour(imageIn, colourType, pixelOffset);
			countIncluded++;
		}
		double average = sum / countIncluded;

		// Set values for first column
		int outputPixelOffset = y * w;
		setPixelColour(imageOut, colourType, outputPixelOffset, average);

		// Slide window one column
		for (int x = 1; x < w; x++) {
			
			// Add new column
			int newColumn = x + size;
			if (newColumn < w) {

				int offset = newColumn + y * w;
				sum += getPixelColour(imageIn, colourType, offset);
				countIncluded++;
			}

			// Remove oldest column
			int oldColumn = x - 1 - size;
			if (oldColumn >= 0) {

				int offset = oldColumn + y * w;
				sum -= getPixelColour(imageIn, colourType, offset);
				countIncluded--;
			}

			average = sum / countIncluded;
			outputPixelOffset = x + y * w;
			setPixelColour(imageOut, colourType, outputPixelOffset, average);
		}
	}
}

// Blur vertical lines (columns) next, again with sliding window
void blurY(AccurateImage *imageOut, AccurateImage *imageIn, int colourType, int size) {

	int h = imageIn->y;
	int w = imageIn->x;

	for (int x = 0; x < w; x++) {

		int countIncluded = 0;
		double sum = 0.0;

		// Summarize pixel values across first row
		for (int y = -size; y <= size; y++) {

			if (y < 0 || y >= h) continue;

			int offset = x + y * w;
			sum += getPixelColour(imageIn, colourType, offset);
			countIncluded++;
		}
		double average = sum / countIncluded;

		// Set values for first row
		int outputPixelOffset = x;
		setPixelColour(imageOut, colourType, outputPixelOffset, average);

		// Slide window one row higher
		for (int y = 1; y < h; y++) {

			// Add new row
			int newRow = y + size;
			if (newRow < h) {

				int offset = x + newRow * w;
				sum += getPixelColour(imageIn, colourType, offset);
				countIncluded++;
			}

			// Remove oldest row
			int oldRow = y - 1 - size;
			if (oldRow >= 0) {

				int offset = x + oldRow * w;
				sum -= getPixelColour(imageIn, colourType, offset);
				countIncluded--;
			}

			average = sum / countIncluded;
			outputPixelOffset = x + y * w;
			setPixelColour(imageOut, colourType, outputPixelOffset, average);
		}
	}
}

// Blur one colour channel with sliding window
void blurIteration(AccurateImage *imageOut, AccurateImage *imageIn, AccurateImage *tempImage, AccurateImage *firstTranspose, AccurateImage *secondTranspose, int colourType, int size) {

	// Blur rows
	blurX(tempImage, imageIn, colourType, size);

	// Transpose image for better cache locality during calculations
	transpose(firstTranspose, tempImage, colourType);

	// Blur columns
	blurX(secondTranspose, firstTranspose, colourType, size);

	// Transpose back
	transpose(imageOut, secondTranspose, colourType);
}

// Perform the final step, and return it as ppm.
PPMImage * imageDifference(AccurateImage *imageInSmall, AccurateImage *imageInLarge) {
	PPMImage *imageOut;
	imageOut = (PPMImage *)malloc(sizeof(PPMImage));
	imageOut->data = (PPMPixel*)malloc(imageInSmall->x * imageInSmall->y * sizeof(PPMPixel));
	
	imageOut->x = imageInSmall->x;
	imageOut->y = imageInSmall->y;

	for(int i = 0; i < imageInSmall->x * imageInSmall->y; i++) {
		double value = (imageInLarge->data[i].red - imageInSmall->data[i].red);
		if(value > 255)
			imageOut->data[i].red = 255;
		else if (value < -1.0) {
			value = 257.0+value;
			if(value > 255)
				imageOut->data[i].red = 255;
			else
				imageOut->data[i].red = floor(value);
		} else if (value > -1.0 && value < 0.0) {
			imageOut->data[i].red = 0;
		} else {
			imageOut->data[i].red = floor(value);
		}

		value = (imageInLarge->data[i].green - imageInSmall->data[i].green);
		if(value > 255)
			imageOut->data[i].green = 255;
		else if (value < -1.0) {
			value = 257.0+value;
			if(value > 255)
				imageOut->data[i].green = 255;
			else
				imageOut->data[i].green = floor(value);
		} else if (value > -1.0 && value < 0.0) {
			imageOut->data[i].green = 0;
		} else {
			imageOut->data[i].green = floor(value);
		}

		value = (imageInLarge->data[i].blue - imageInSmall->data[i].blue);
		if(value > 255)
			imageOut->data[i].blue = 255;
		else if (value < -1.0) {
			value = 257.0+value;
			if(value > 255)
				imageOut->data[i].blue = 255;
			else
				imageOut->data[i].blue = floor(value);
		} else if (value > -1.0 && value < 0.0) {
			imageOut->data[i].blue = 0;
		} else {
			imageOut->data[i].blue = floor(value);
		}
	}
	return imageOut;
}


int main(int argc, char** argv) {
    // read image
    PPMImage *image;
    // select where to read the image from
    if(argc > 1) {
        // from file for debugging (with argument)
        image = readPPM("flower.ppm");
    } else {
        // from stdin for cmb
        image = readStreamPPM(stdin);
    }
	
	// Need to set up an temporary image to perform operations on, to ensure all row operations
	// blurY operates on pixels after blurX, and not updated values during blurY
	AccurateImage *tempImage = (AccurateImage*)malloc(sizeof(AccurateImage));
	tempImage->data = (AccuratePixel*)malloc(sizeof(AccuratePixel) * image->x * image->y);
	tempImage->x = image->x;
	tempImage->y = image->y;

	AccurateImage *firstTranspose = (AccurateImage*)malloc(sizeof(AccurateImage));
	firstTranspose->data = (AccuratePixel*)malloc(sizeof(AccuratePixel) * image->x * image->y);
	firstTranspose->x = image->y;
	firstTranspose->y = image->x;

	AccurateImage *secondTranspose = (AccurateImage*)malloc(sizeof(AccurateImage));
	secondTranspose->data = (AccuratePixel*)malloc(sizeof(AccuratePixel) * image->x * image->y);
	secondTranspose->x = image->y;
	secondTranspose->y = image->x;
	
	AccurateImage *imageAccurate1_tiny = convertToAccurateImage(image);
	AccurateImage *imageAccurate2_tiny = convertToAccurateImage(image);
	
	// Process the tiny case:
	for(int colour = 0; colour < 3; colour++) {
		int size = 2;
        blurIteration(imageAccurate2_tiny, imageAccurate1_tiny, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate1_tiny, imageAccurate2_tiny, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate2_tiny, imageAccurate1_tiny, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate1_tiny, imageAccurate2_tiny, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate2_tiny, imageAccurate1_tiny, tempImage, firstTranspose, secondTranspose, colour, size);
	}
	
	
	AccurateImage *imageAccurate1_small = convertToAccurateImage(image);
	AccurateImage *imageAccurate2_small = convertToAccurateImage(image);
	
	// Process the small case:
	for(int colour = 0; colour < 3; colour++) {
		int size = 3;
        blurIteration(imageAccurate2_small, imageAccurate1_small, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate1_small, imageAccurate2_small, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate2_small, imageAccurate1_small, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate1_small, imageAccurate2_small, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate2_small, imageAccurate1_small, tempImage, firstTranspose, secondTranspose, colour, size);
	}

    // an intermediate step can be saved for debugging like this
//    writePPM("imageAccurate2_tiny.ppm", convertToPPPMImage(imageAccurate2_tiny));
	
	AccurateImage *imageAccurate1_medium = convertToAccurateImage(image);
	AccurateImage *imageAccurate2_medium = convertToAccurateImage(image);
	
	// Process the medium case:
	for(int colour = 0; colour < 3; colour++) {
		int size = 5;
        blurIteration(imageAccurate2_medium, imageAccurate1_medium, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate1_medium, imageAccurate2_medium, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate2_medium, imageAccurate1_medium, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate1_medium, imageAccurate2_medium, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate2_medium, imageAccurate1_medium, tempImage, firstTranspose, secondTranspose, colour, size);
	}
	
	AccurateImage *imageAccurate1_large = convertToAccurateImage(image);
	AccurateImage *imageAccurate2_large = convertToAccurateImage(image);
	
	// Do each color channel
	for(int colour = 0; colour < 3; colour++) {
		int size = 8;
        blurIteration(imageAccurate2_large, imageAccurate1_large, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate1_large, imageAccurate2_large, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate2_large, imageAccurate1_large, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate1_large, imageAccurate2_large, tempImage, firstTranspose, secondTranspose, colour, size);
        blurIteration(imageAccurate2_large, imageAccurate1_large, tempImage, firstTranspose, secondTranspose, colour, size);
	}
	// calculate difference
	PPMImage *final_tiny = imageDifference(imageAccurate2_tiny, imageAccurate2_small);
    PPMImage *final_small = imageDifference(imageAccurate2_small, imageAccurate2_medium);
    PPMImage *final_medium = imageDifference(imageAccurate2_medium, imageAccurate2_large);
	// Save the images.
    if(argc > 1) {
        writePPM("flower_tiny.ppm", final_tiny);
        writePPM("flower_small.ppm", final_small);
        writePPM("flower_medium.ppm", final_medium);
    } else {
        writeStreamPPM(stdout, final_tiny);
        writeStreamPPM(stdout, final_small);
        writeStreamPPM(stdout, final_medium);
    }
	
	// Free temporary image
	free(tempImage->data);
	free(tempImage);

	free(firstTranspose->data);
	free(firstTranspose);

	free(secondTranspose->data);
	free(secondTranspose);
}

